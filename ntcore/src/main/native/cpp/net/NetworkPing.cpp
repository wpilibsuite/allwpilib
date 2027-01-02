// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "NetworkPing.hpp"

#include <algorithm>

#include "WireConnection.hpp"

using namespace wpi::nt::net;

bool NetworkPing::Send(uint64_t curTimeMs,
                       wpi::util::function_ref<void()> drain) {
  if (curTimeMs < m_nextPingTimeMs) {
    return true;
  }
  // Start the response window on the first attempt, even if the ping
  // cannot fit. Sending pings does not extend the response window.
  if (!m_timeoutStartMs) {
    m_timeoutStartMs = curTimeMs;
  }
  auto lastData = (std::max)(m_wire.GetLastReceivedTime(), *m_timeoutStartMs);
  if (curTimeMs > lastData + PING_TIMEOUT_MS) {
    m_wire.Disconnect("connection timed out");
    return false;
  }
  // Drain before the next batch can refill the queue. If the wire is still
  // busy, leave the ping due for the next send.
  if (!m_wire.CanSendPing()) {
    drain();
    if (!m_wire.CanSendPing()) {
      return true;
    }
  }
  m_wire.SendPing(curTimeMs);
  m_nextPingTimeMs = curTimeMs + PING_INTERVAL_MS;
  return true;
}
