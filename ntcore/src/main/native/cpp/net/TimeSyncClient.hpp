// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "net/ClockEstimator.hpp"
#include "net/TimeSyncStructs.hpp"
#include "wpi/net/EventLoopRunner.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/net/uv/Udp.hpp"
#include "wpi/util/Logger.hpp"

namespace wpi::tsp {

class TimeSyncClient {
 public:
  /**
   * Starts acquisition immediately on a dedicated UDP loop.
   *
   * @param logger Logger for protocol errors.
   * @param server IPv4 address of the connected NetworkTables server.
   * @param port UDP port of the server.
   * @param callback Receives clock snapshots on the UDP loop.
   */
  TimeSyncClient(wpi::util::Logger& logger, std::string_view server,
                 unsigned int port, std::function<void(ClockModel)> callback);
  /** Stops the UDP loop before destroying callback state. */
  ~TimeSyncClient();

  /** @return True if the UDP socket and acquisition timer started. */
  bool IsRunning() const { return m_running; }

 private:
  void Tick();
  void UdpCallback(std::span<const uint8_t> data,
                   std::chrono::nanoseconds received);

  wpi::util::Logger& m_logger;
  std::function<void(ClockModel)> m_callback;
  bool m_running = false;
  ClockEstimator m_estimator;
  std::optional<TspPing> m_lastPing;
  wpi::net::EventLoopRunner m_loopRunner;
  std::shared_ptr<wpi::net::uv::Udp> m_udp;
  std::shared_ptr<wpi::net::uv::Timer> m_timer;
};

}  // namespace wpi::tsp
