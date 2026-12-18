// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "NetworkPing.hpp"

#include "WireConnection.hpp"

using namespace wpi::nt::net;

bool NetworkPing::Send(uint64_t curTimeMs) {
  if (curTimeMs < m_nextPingTimeMs) {
    return true;
  }
  // A peer may complete the upgrade but never send its first frame.
  // Sending another ping must not extend that peer's deadline.
  if (m_nextPingTimeMs == 0) {
    m_firstPingTimeMs = curTimeMs;
  }
  uint64_t lastData = m_wire.GetLastReceivedTime();
  if (lastData == 0) {
    lastData = m_firstPingTimeMs;
  }
  if (m_nextPingTimeMs != 0 && curTimeMs > lastData + PING_TIMEOUT_MS) {
    m_wire.Disconnect("connection timed out");
    return false;
  }
  m_wire.SendPing(curTimeMs);
  m_nextPingTimeMs = curTimeMs + PING_INTERVAL_MS;
  return true;
}
