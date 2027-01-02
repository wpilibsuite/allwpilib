// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <optional>

#include "wpi/util/function_ref.hpp"

namespace wpi::nt::net {

class WireConnection;

class NetworkPing {
 public:
  static constexpr uint32_t PING_INTERVAL_MS = 200;
  static constexpr uint32_t PING_TIMEOUT_MS = 1000;

  explicit NetworkPing(WireConnection& wire) : m_wire{wire} {}

  /**
   * Checks for a timeout and sends a heartbeat when due.
   *
   * @param curTimeMs current time in milliseconds
   * @param drain attempts to free space for the heartbeat
   * @return False if the connection timed out.
   */
  bool Send(uint64_t curTimeMs, wpi::util::function_ref<void()> drain);

  /**
   * Starts a fresh response window when the server drains a backlog
   * while reads are paused or resumes reading.
   *
   * @param curTimeMs current time in milliseconds
   */
  void ResetTimeout(uint64_t curTimeMs) { m_timeoutStartMs = curTimeMs; }

 private:
  WireConnection& m_wire;
  uint64_t m_nextPingTimeMs{0};
  std::optional<uint64_t> m_timeoutStartMs;
};

}  // namespace wpi::nt::net
