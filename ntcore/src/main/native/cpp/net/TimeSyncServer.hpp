// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <memory>
#include <string_view>

#include "wpi/net/EventLoopRunner.hpp"
#include "wpi/net/uv/Buffer.hpp"
#include "wpi/net/uv/Udp.hpp"
#include "wpi/nt/ntcore_c.h"
#include "wpi/util/Logger.hpp"

namespace wpi::tsp {

class TimeSyncServer {
  wpi::util::Logger& m_logger;
  wpi::net::EventLoopRunner m_loopRunner;
  std::shared_ptr<wpi::net::uv::Udp> m_udp;
  bool m_listening = false;

 public:
  /**
   * Starts a UDP listener for time-sync pings.
   *
   * @param logger Logger for protocol errors.
   * @param listenAddress Local IPv4 address, or empty for all interfaces.
   * @param port UDP port matching the NetworkTables server's TCP port.
   */
  TimeSyncServer(wpi::util::Logger& logger, std::string_view listenAddress,
                 unsigned int port = NT_DEFAULT_PORT);

  /** Stops the UDP loop before destroying callback state. */
  ~TimeSyncServer();

  /** @return True if the UDP socket successfully bound and started receiving.
   */
  bool IsListening() const { return m_listening; }

 private:
  void UdpCallback(wpi::net::uv::Buffer& buf, size_t nbytes,
                   const sockaddr& sender, unsigned flags);
};

}  // namespace wpi::tsp
