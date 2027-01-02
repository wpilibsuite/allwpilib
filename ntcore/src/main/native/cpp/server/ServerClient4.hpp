// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string_view>
#include <vector>

#include "net/NetworkOutgoingQueue.hpp"
#include "net/NetworkPing.hpp"
#include "net/WireConnection.hpp"
#include "server/Functions.hpp"
#include "server/ServerClient4Base.hpp"
#include "wpi/util/DenseMap.hpp"

namespace wpi::nt::server {

class ServerClient4 final : public ServerClient4Base {
 public:
  ServerClient4(std::string_view name, std::string_view connInfo, bool local,
                net::WireConnection& wire, SetPeriodicFunc setPeriodic,
                ServerStorage& storage, int id, wpi::util::Logger& logger);

  bool ProcessIncomingText(std::string_view data) final;
  bool ProcessIncomingBinary(std::span<const uint8_t> data) final;

  bool ProcessIncomingMessages(size_t max) final {
    if (m_waitingForInitial || m_waitingForPublish) {
      return false;
    }
    bool more = DoProcessIncomingMessages(m_incoming, max);
    if (m_waitingForInitial || m_waitingForPublish || m_disconnected) {
      return false;
    }
    if (!more) {
      m_wire.StartRead();
    }
    return more;
  }

  void SendValue(ServerTopic* topic, const Value& value,
                 net::ValueSendMode mode) final;
  void SendAnnounce(ServerTopic* topic, std::optional<int> pubuid) final;
  void SendUnannounce(ServerTopic* topic) final;
  void SendPropertiesUpdate(ServerTopic* topic, const wpi::util::json& update,
                            bool ack) final;
  bool SendOutgoing(uint64_t curTimeMs, bool flush) final;

  void Flush() final {}

  void UpdatePeriod(TopicClientData& tcd, ServerTopic* topic) final;

 public:
  net::WireConnection& m_wire;

 private:
  bool CanProcessPublish(std::string_view name) final;
  bool HasPublishSpace();
  bool SendInitialAnnounce(ServerTopic* topic) final;
  bool SendInitialValue(ServerTopic* topic) final;
  void MarkInitialPending(ServerTopic* topic);
  bool TrySendAnnounce(ServerTopic* topic, std::optional<int> pubuid,
                       size_t batchLimit, bool directOnly = false);
  void ResumeInitialSend();
  void DeferEvent(unsigned int id, const Value& value, net::ValueSendMode mode);
  bool TrySendDeferredAnnounce(ServerTopic* topic);
  bool FinishEvents(unsigned int id, ServerTopic* topic);

  using OutgoingQueue = net::NetworkOutgoingQueue<net::ServerMessage>;
  // Events waiting for an announcement, including any later sendAll updates.
  wpi::util::DenseMap<unsigned int, std::vector<OutgoingQueue::DeferredValue>>
      m_pendingEvents;
  size_t m_pendingEventBytes = 0;
  size_t m_nextInitial = SIZE_MAX;
  bool m_waitingForPublish = false;
  net::NetworkPing m_ping;
  net::NetworkIncomingClientQueue m_incoming;
  OutgoingQueue m_outgoing;
};

}  // namespace wpi::nt::server
