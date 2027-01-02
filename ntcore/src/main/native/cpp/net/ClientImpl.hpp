// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "MessageHandler.hpp"
#include "NetworkOutgoingQueue.hpp"
#include "NetworkPing.hpp"
#include "PubSubOptions.hpp"
#include "WireConnection.hpp"
#include "WireDecoder.hpp"
#include "wpi/util/DenseMap.hpp"

namespace wpi::util {
class Logger;
}  // namespace wpi::util

namespace wpi::nt {
class PubSubOptionsImpl;
class Value;
}  // namespace wpi::nt

namespace wpi::nt::net {

struct ClientMessage;
class WireConnection;

class ClientImpl final : private ServerMessageHandler {
 public:
  ClientImpl(
      uint64_t curTimeMs, WireConnection& wire, bool local,
      wpi::util::Logger& logger,
      std::function<void(int64_t serverTimeOffset, int64_t rtt2, bool valid)>
          timeSyncUpdated,
      std::function<void(uint32_t repeatMs)> setPeriodic);

  void ProcessIncomingText(std::string_view data);
  void ProcessIncomingBinary(uint64_t curTimeMs, std::span<const uint8_t> data);
  /** Returns whether another block can be read from the local queue. */
  bool CanReadLocal() const;

  /** Processes one block of local messages in order. */
  void HandleLocal(std::span<ClientMessage> msgs);

  void SendOutgoing(uint64_t curTimeMs, bool flush);

  void SetLocal(ServerMessageHandler* local) { m_local = local; }
  /** Marks the end of the messages supplied by StartNetwork(). */
  void SendInitial();

 private:
  struct PublisherData {
    PubSubOptionsImpl options;
    // in options as double, but copy here as integer; rounded to the nearest
    // 10 ms
    uint32_t periodMs;
  };

  void FinishStartup();
  void UpdatePeriodic();
  void HandleMessage(ClientMessage& elem);

  // ServerMessageHandler interface
  int ServerAnnounce(std::string_view name, int id, std::string_view typeStr,
                     const wpi::util::json& properties,
                     std::optional<int> pubuid) final;
  void ServerUnannounce(std::string_view name, int id) final;
  void ServerPropertiesUpdate(std::string_view name,
                              const wpi::util::json& update, bool ack) final;
  void ServerSetValue(int topicId, const Value& value) final;

  void Publish(int pubuid, std::string_view name, std::string_view typeStr,
               const wpi::util::json& properties,
               const PubSubOptionsImpl& options);
  void Unpublish(int pubuid, ClientMessage&& msg);
  void SetValue(int pubuid, const Value& value);

  WireConnection& m_wire;
  wpi::util::Logger& m_logger;
  ServerMessageHandler* m_local{nullptr};
  std::function<void(int64_t serverTimeOffset, int64_t rtt2, bool valid)>
      m_timeSyncUpdated;
  std::function<void(uint32_t repeatMs)> m_setPeriodic;

  // indexed by publisher index
  std::vector<std::unique_ptr<PublisherData>> m_publishers;

  // indexed by server-provided topic id
  wpi::util::DenseMap<int, int> m_topicMap;

  // ping
  NetworkPing m_ping;

  // timestamp handling
  static constexpr uint32_t RTT_INTERVAL_MS = 3000;
  uint64_t m_nextPingTimeMs{0};
  uint64_t m_pongTimeMs{0};
  int64_t m_rtt2Ns{(std::numeric_limits<int64_t>::max)()};
  bool m_haveTimeOffset{false};

  // periodic sweep handling
  static constexpr uint32_t MIN_PERIOD_MS = 5;
  static constexpr uint32_t MAX_PERIOD_MS = NetworkPing::PING_INTERVAL_MS;
  uint32_t m_periodMs{MAX_PERIOD_MS};

  // outgoing queue
  enum class Startup { READING, DRAINING, COMPLETE };
  Startup m_startup = Startup::READING;
  size_t m_initialBatchLimit;
  // At most the unread tail of one local input block. Further messages
  // stay in the local queue until this block has drained.
  std::deque<ClientMessage> m_pending;
  NetworkOutgoingQueue<ClientMessage> m_outgoing;
};

}  // namespace wpi::nt::net
