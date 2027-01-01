// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "wpi/net/MulticastResolverClient.hpp"
#include "wpi/util/Signal.h"

namespace wpi::util {
class Logger;
}  // namespace wpi::util

namespace wpi::net {
namespace uv {
class Loop;
}  // namespace uv

class SystemcoreResolverClient
    : public std::enable_shared_from_this<SystemcoreResolverClient> {
  struct private_init {};

 public:
  using ServiceData = MulticastResolverClient::ServiceData;

  struct ServerData {
    std::string serviceName;
    std::string host;
    unsigned int port = 0;
  };

  static std::shared_ptr<SystemcoreResolverClient> Create(
      wpi::net::uv::Loop& loop, wpi::util::Logger& logger, unsigned int port);
  static std::shared_ptr<SystemcoreResolverClient> Create(
      wpi::net::uv::Loop& loop, wpi::util::Logger& logger,
      std::string_view team, unsigned int port);

  /**
   * Starts a single continuous browse for FIRST Systemcore services.
   *
   * Only serviceResolved is emitted. The caller controls the browse lifetime
   * with Close() and can create a new client to start a fresh browse.
   * Unlike Create(), this does not restart the browse every second.
   *
   * @param loop event loop that receives results
   * @param logger logger for resolver warnings
   * @return The client, or nullptr if mDNS is unavailable or initialization
   *         otherwise fails.
   */
  static std::shared_ptr<SystemcoreResolverClient> CreateForDiscovery(
      wpi::net::uv::Loop& loop, wpi::util::Logger& logger);

  SystemcoreResolverClient(wpi::net::uv::Loop& loop, wpi::util::Logger& logger,
                           std::optional<std::string> team,
                           std::optional<unsigned int> port,
                           const private_init&);
  ~SystemcoreResolverClient();
  SystemcoreResolverClient(const SystemcoreResolverClient&) = delete;
  SystemcoreResolverClient& operator=(const SystemcoreResolverClient&) = delete;

  void Close();

  wpi::util::sig::Signal<ServerData> serverResolved;

  /**
   * Emitted for every FIRST Systemcore before applying the optional team
   * filter for serverResolved. The original hostname, address, advertised port
   * and TXT records are available for the duration of the callback.
   */
  wpi::util::sig::Signal<const ServiceData&> serviceResolved;

 private:
  friend class SystemcoreResolverClientTest;

  bool Init();
  void HandleResolved(ServiceData data);

  wpi::net::uv::Loop& m_loop;
  wpi::util::Logger& m_logger;
  std::optional<std::string> m_team;
  std::optional<unsigned int> m_port;

  std::shared_ptr<MulticastResolverClient> m_resolver;
};

}  // namespace wpi::net
