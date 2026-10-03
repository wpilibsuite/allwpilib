// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "ServerClient4.hpp"

#include <string>

#include "Log.hpp"
#include "ProtocolVersions.hpp"
#include "net/WireDecoder.hpp"
#include "server/ServerStorage.hpp"
#include "server/ServerTopic.hpp"
#include "wpi/util/timestamp.hpp"

using namespace wpi::nt::server;

ServerClient4::ServerClient4(std::string_view name, std::string_view connInfo,
                             bool local, net::WireConnection& wire,
                             SetPeriodicFunc setPeriodic,
                             ServerStorage& storage, int id,
                             wpi::util::Logger& logger)
    : ServerClient4Base{name,    connInfo, local, setPeriodic,
                        storage, id,       logger},
      m_wire{wire},
      m_ping{wire},
      m_incoming{logger},
      m_outgoing{wire, local} {
  // Publish replies and NT 4.1 pings don't require a subscription.
  if (!m_local || m_wire.GetVersion() >= NT_4_1) {
    m_setPeriodic(m_periodMs);
  }

  // create client meta topics
  m_metaPub = storage.CreateMetaTopic(std::format("$clientpub${}", name));
  m_metaSub = storage.CreateMetaTopic(std::format("$clientsub${}", name));

  // update meta topics
  UpdateMetaClientPub();
  UpdateMetaClientSub();
}

bool ServerClient4::ProcessIncomingText(std::string_view data) {
  constexpr int MAX_IMM_PROCESSING = 10;
  bool queueWasEmpty = m_incoming.empty();
  // can't directly process, because we don't know how big it is
  WireDecodeText(data, m_incoming, m_logger);
  if (queueWasEmpty &&
      DoProcessIncomingMessages(m_incoming, MAX_IMM_PROCESSING) &&
      !m_disconnected) {
    m_wire.StopRead();
    return true;
  }
  return false;
}

bool ServerClient4::ProcessIncomingBinary(std::span<const uint8_t> data) {
  constexpr int MAX_IMM_PROCESSING = 10;
  // if we've already queued, keep queuing
  int count = m_incoming.empty() ? 0 : MAX_IMM_PROCESSING;
  while (!data.empty() && !m_disconnected) {
    // decode message
    int pubuid;
    Value value;
    std::string error;
    if (!net::WireDecodeBinary(&data, &pubuid, &value, &error, 0,
                               m_wire.GetVersion())) {
      m_wire.Disconnect(std::format("binary decode error: {}", error));
      break;
    }

    // respond to RTT ping
    if (pubuid == -1) {
      auto now = wpi::util::Now();
      DEBUG4("RTT ping from {}, responding with time={}", m_id, now);
      m_wire.SendBinary([&](auto& os) {
        net::WireEncodeBinary(os, -1, now, value, m_wire.GetVersion());
      });
      continue;
    }

    // handle value set
    if (++count < MAX_IMM_PROCESSING) {
      ClientSetValue(pubuid, value);
    } else {
      m_incoming.ClientSetValue(pubuid, value);
    }
  }
  if (count >= MAX_IMM_PROCESSING && !m_disconnected) {
    m_wire.StopRead();
    return true;
  }
  return false;
}

void ServerClient4::SendValue(ServerTopic* topic, const Value& value,
                              net::ValueSendMode mode) {
  if (!m_disconnected) {
    m_outgoing.SendValue(topic->id, value, mode);
  }
}

void ServerClient4::SendAnnounce(ServerTopic* topic,
                                 std::optional<int> pubuid) {
  if (m_disconnected) {
    return;
  }
  auto& sent = topic->clients[this].announced;
  // Allow publish-triggered announcements (with pubuid) even if a
  // subscription-triggered announcement was already sent, as the spec requires
  // the server to respond to publish messages with an announcement containing
  // the pubuid.
  if (sent && !pubuid.has_value()) {
    return;
  }
  sent = true;

  if (m_local) {
    int unsent = m_wire.WriteText([&](auto& os) {
      net::WireEncodeAnnounce(os, topic->name, topic->id, topic->typeStr,
                              topic->properties, pubuid);
    });
    if (unsent < 0 || m_disconnected) {
      return;  // error
    }
    if (unsent == 0 && (m_wire.Flush() <= 0 || m_disconnected)) {
      return;
    }
  }
  m_outgoing.SendMessageToServer(
      topic->id, net::AnnounceMsg{topic->name, static_cast<int>(topic->id),
                                  topic->typeStr, pubuid, topic->properties});
}

void ServerClient4::SendUnannounce(ServerTopic* topic) {
  if (m_disconnected) {
    return;
  }

  if (m_local) {
    int unsent = m_wire.WriteText([&](auto& os) {
      net::WireEncodeUnannounce(os, topic->name, topic->id);
    });
    if (unsent < 0 || m_disconnected) {
      return;  // error
    }
    if (unsent == 0 && (m_wire.Flush() <= 0 || m_disconnected)) {
      return;
    }
  }
  m_outgoing.SendMessageToServer(
      topic->id, net::UnannounceMsg{topic->name, static_cast<int>(topic->id)});
  m_outgoing.EraseId(topic->id);
}

void ServerClient4::SendPropertiesUpdate(ServerTopic* topic,
                                         const wpi::util::json& update,
                                         bool ack) {
  if (m_disconnected) {
    return;
  }

  if (m_local) {
    int unsent = m_wire.WriteText([&](auto& os) {
      net::WireEncodePropertiesUpdate(os, topic->name, update, ack);
    });
    if (unsent < 0 || m_disconnected) {
      return;  // error
    }
    if (unsent == 0 && (m_wire.Flush() <= 0 || m_disconnected)) {
      return;
    }
  }
  m_outgoing.SendMessageToServer(
      topic->id, net::PropertiesUpdateMsg{topic->name, update, ack});
}

void ServerClient4::SendOutgoing(uint64_t curTimeMs, bool flush) {
  if (m_wire.GetVersion() >= NT_4_1) {
    if (!m_ping.Send(curTimeMs) || m_disconnected) {
      return;
    }
  }
  m_outgoing.SendOutgoing(curTimeMs, flush);
}

void ServerClient4::UpdatePeriod(TopicClientData& tcd, ServerTopic* topic) {
  // Pending messages still need to drain after the last unsubscribe.
  uint32_t period = PubSubOptionsImpl::DEFAULT_PERIODIC_MS;
  if (!tcd.subscribers.empty()) {
    period = net::CalculatePeriod(tcd.subscribers,
                                  [](auto& x) { return x->GetPeriodMs(); });
  }
  DEBUG4("updating {} period to {} ms", topic->name, period);
  m_outgoing.SetPeriod(topic->id, period);
}
