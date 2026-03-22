// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "ServerImpl.hpp"

#include <stdint.h>

#include <cmath>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Log.hpp"
#include "server/MessagePackWriter.hpp"
#include "server/ServerClient4.hpp"
#include "server/ServerClientLocal.hpp"
#include "wpi/util/MessagePack.hpp"
#include "wpi/util/scope"

using namespace wpi::nt;
using namespace wpi::nt::server;
using namespace mpack;

ServerImpl::ServerImpl(wpi::util::Logger& logger, unsigned int port)
    : m_logger{logger},
      m_storage{logger,
                [this](ServerTopic* topic, ServerClient* client) {
                  SendAnnounce(topic, client);
                }},
      m_tspServer{logger, port} {
  // local is client 0
  m_clients.emplace_back(
      std::make_unique<ServerClientLocal>(m_storage, 0, logger));
  m_localClient = static_cast<ServerClientLocal*>(m_clients.back().get());

  // create server meta topics
  m_metaClients = m_storage.CreateMetaTopic("$clients");

  // always start TSP
  m_tspServer.Start();
}

// A wire write can synchronously close a connection. Finish the outermost
// operation before changing topic or subscriber lists. Cleanup can itself
// disconnect more clients, so keep deferring until all changes are applied.
auto ServerImpl::DeferClientChanges() {
  bool nested = std::exchange(m_processing, true);
  return wpi::util::scope_exit{[this, nested] {
    if (nested) {
      return;
    }
    while (!m_removedClients.empty() || m_pendingConnections) {
      if (!m_removedClients.empty()) {
        auto client = std::move(m_removedClients.back());
        m_removedClients.pop_back();
        m_storage.RemoveClient(client.get());
      } else {
        auto conns = std::exchange(m_pendingConnections, std::nullopt);
        UpdateMetaClients(*conns);
      }
    }
    m_processing = false;
  }};
}

std::pair<std::string, int> ServerImpl::AddClient(std::string_view name,
                                                  std::string_view connInfo,
                                                  bool local,
                                                  net::WireConnection& wire,
                                                  SetPeriodicFunc setPeriodic) {
  auto guard = DeferClientChanges();
  if (name.empty()) {
    name = "NT4";
  }
  size_t index = GetEmptyClientSlot();

  // ensure name is unique by suffixing index
  std::string dedupName = std::format("{}@{}", name, index);

  auto& clientData = m_clients[index];
  clientData = std::make_unique<ServerClient4>(dedupName, connInfo, local, wire,
                                               std::move(setPeriodic),
                                               m_storage, index, m_logger);

  DEBUG3("AddClient('{}', '{}') -> {}", name, connInfo, index);
  return {std::move(dedupName), index};
}

void ServerImpl::RemoveClient(int clientId) {
  auto guard = DeferClientChanges();
  DEBUG3("RemoveClient({})", clientId);
  auto& client = m_clients[clientId];
  if (client) {
    client->MarkDisconnected();
    m_removedClients.emplace_back(std::move(client));
  }
}

void ServerImpl::ConnectionsChanged(std::vector<ConnectionInfo> conns) {
  auto guard = DeferClientChanges();
  m_pendingConnections = std::move(conns);
}

size_t ServerImpl::GetEmptyClientSlot() {
  size_t size = m_clients.size();
  // find an empty slot
  // just do a linear search as number of clients is typically small (<10)
  for (size_t i = 0, end = size; i < end; ++i) {
    if (!m_clients[i]) {
      bool pendingRemoval = false;
      for (auto&& removed : m_removedClients) {
        if (static_cast<size_t>(removed->GetId()) == i) {
          pendingRemoval = true;
          break;
        }
      }
      if (!pendingRemoval) {
        return i;
      }
    }
  }
  m_clients.emplace_back();
  return size;
}

void ServerImpl::SendAnnounce(ServerTopic* topic, ServerClient* client) {
  for (size_t i = 0, count = m_clients.size(); i < count; ++i) {
    auto aClient = m_clients[i].get();
    if (!aClient) {
      continue;
    }

    // look for subscriber matching prefixes
    wpi::util::SmallVector<ServerSubscriber*, 16> subscribersBuf;
    auto subscribers =
        aClient->GetSubscribers(topic->name, topic->special, subscribersBuf);

    // don't announce to this client if no subscribers
    if (subscribers.empty()) {
      continue;
    }

    auto& tcd = topic->clients[aClient];
    bool added = false;
    for (auto subscriber : subscribers) {
      if (tcd.AddSubscriber(subscriber)) {
        added = true;
      }
    }
    if (added) {
      aClient->UpdatePeriod(tcd, topic);
    }

    if (aClient == client) {
      continue;  // don't announce to requesting client again
    }

    DEBUG4("client {}: announce {} properties {}", aClient->GetId(),
           topic->name, topic->properties.to_string());
    aClient->SendAnnounce(topic, std::nullopt);
  }
}

void ServerImpl::UpdateMetaClients(const std::vector<ConnectionInfo>& conns) {
  Writer w;
  mpack_start_array(&w, conns.size());
  for (auto&& conn : conns) {
    mpack_start_map(&w, 3);
    mpack_write_str(&w, "id");
    mpack_write_str(&w, conn.remote_id);
    mpack_write_str(&w, "conn");
    mpack_write_str(&w, std::format("{}:{}", conn.remote_ip, conn.remote_port));
    mpack_write_str(&w, "ver");
    mpack_write_u16(&w, conn.protocol_version);
    mpack_finish_map(&w);
  }
  mpack_finish_array(&w);
  if (mpack_writer_destroy(&w) == mpack_ok) {
    m_storage.SetValue(nullptr, m_metaClients,
                       Value::MakeRaw(std::move(w.bytes)));
  } else {
    DEBUG4("failed to encode $clients");
  }
}

void ServerImpl::SendAllOutgoing(uint64_t curTimeMs, bool flush) {
  auto guard = DeferClientChanges();
  for (size_t i = 0, count = m_clients.size(); i < count; ++i) {
    auto client = m_clients[i].get();
    if (client) {
      client->SendOutgoing(curTimeMs, flush);
    }
  }
}

void ServerImpl::SendOutgoing(int clientId, uint64_t curTimeMs) {
  auto guard = DeferClientChanges();
  if (auto client = m_clients[clientId].get()) {
    client->SendOutgoing(curTimeMs, false);
  }
}

void ServerImpl::SetLocal(net::ServerMessageHandler* local,
                          net::ClientMessageQueue* queue) {
  DEBUG4("SetLocal()");
  m_localClient->SetLocal(local, queue);
}

bool ServerImpl::ProcessIncomingText(int clientId, std::string_view data) {
  auto guard = DeferClientChanges();
  if (auto client = m_clients[clientId].get()) {
    return client->ProcessIncomingText(data);
  } else {
    return false;
  }
}

bool ServerImpl::ProcessIncomingBinary(int clientId,
                                       std::span<const uint8_t> data) {
  auto guard = DeferClientChanges();
  if (auto client = m_clients[clientId].get()) {
    return client->ProcessIncomingBinary(data);
  } else {
    return false;
  }
}

bool ServerImpl::ProcessIncomingMessages(size_t max) {
  auto guard = DeferClientChanges();
  DEBUG4("ProcessIncomingMessages({})", max);
  bool rv = false;
  for (size_t i = 0, count = m_clients.size(); i < count; ++i) {
    auto client = m_clients[i].get();
    if (client && client->ProcessIncomingMessages(max)) {
      rv = true;
    }
  }
  return rv;
}

bool ServerImpl::ProcessLocalMessages(size_t max) {
  auto guard = DeferClientChanges();
  DEBUG4("ProcessLocalMessages({})", max);
  return m_localClient->ProcessIncomingMessages(max);
}

std::string ServerImpl::LoadPersistent(std::string_view in) {
  auto guard = DeferClientChanges();
  return m_storage.LoadPersistent(in);
}

std::string ServerImpl::DumpPersistent() {
  std::string rv;
  wpi::util::raw_string_ostream os{rv};
  m_storage.DumpPersistent(os);
  os.flush();
  return rv;
}
