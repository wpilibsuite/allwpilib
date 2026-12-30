// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "server/Functions.hpp"
#include "server/ServerClient.hpp"
#include "server/ServerStorage.hpp"
#include "wpi/nt/ntcore_cpp.hpp"

namespace wpi::util {
class Logger;
}  // namespace wpi::util

namespace wpi::nt::net {
class ClientMessageQueue;
class LocalInterface;
class ServerMessageHandler;
class WireConnection;
}  // namespace wpi::nt::net

namespace wpi::nt::net3 {
class WireConnection3;
}  // namespace wpi::nt::net3

namespace wpi::nt::server {

class ServerClientLocal;
struct ServerTopic;

class ServerImpl final {
 public:
  explicit ServerImpl(wpi::util::Logger& logger);

  /**
   * Sends pending messages to all clients.
   *
   * @param curTimeMs current time in milliseconds
   * @param flush send even if a transmission period has not elapsed
   * @return True if any client needs incoming message processing to resume.
   */
  bool SendAllOutgoing(uint64_t curTimeMs, bool flush);

  /**
   * Sends a client's pending messages on its periodic timer.
   *
   * @param clientId client to service
   * @param curTimeMs current time in milliseconds
   * @return True if incoming message processing should resume.
   */
  bool SendOutgoing(int clientId, uint64_t curTimeMs);

  void SetLocal(net::ServerMessageHandler* local,
                net::ClientMessageQueue* queue);

  // these return true if any messages have been queued for later processing
  bool ProcessIncomingText(int clientId, std::string_view data);
  bool ProcessIncomingBinary(int clientId, std::span<const uint8_t> data);

  // later processing -- returns true if more to process
  bool ProcessIncomingMessages(size_t max);
  bool ProcessLocalMessages(size_t max);

  // Returns -1 if cannot add client (e.g. due to duplicate name).
  // The wire must live until the server call that triggered removal returns.
  std::pair<std::string, int> AddClient(std::string_view name,
                                        std::string_view connInfo, bool local,
                                        net::WireConnection& wire,
                                        SetPeriodicFunc setPeriodic);
  void RemoveClient(int clientId);

  void ConnectionsChanged(std::vector<ConnectionInfo> conns);

  // if any persistent values changed since the last call to this function
  bool PersistentChanged() { return m_storage.PersistentChanged(); }

  std::string DumpPersistent();
  // returns newline-separated errors
  std::string LoadPersistent(std::string_view in);

 private:
  wpi::util::Logger& m_logger;

  ServerClientLocal* m_localClient;
  std::vector<std::unique_ptr<ServerClient>> m_clients;

  bool m_processing = false;
  std::vector<std::unique_ptr<ServerClient>> m_removedClients;
  std::optional<std::vector<ConnectionInfo>> m_pendingConnections;

  ServerStorage m_storage;

  // global meta topics (other meta topics are linked to from the specific
  // client or topic)
  ServerTopic* m_metaClients;

  size_t GetEmptyClientSlot();
  auto DeferClientChanges();
  void SendAnnounce(ServerTopic* topic, ServerClient* client);
  void UpdateMetaClients(const std::vector<ConnectionInfo>& conns);
};

}  // namespace wpi::nt::server
