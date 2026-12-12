// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "wpi/net/BluetoothLEPacketClient.hpp"

namespace wpi::net::detail {

// WinRT signals completion of each GATT write. Start the next write from that
// callback to keep one write in flight. A QUEUED command occupies the single
// command slot until completion, even after it moves from pending to in flight.
class BluetoothGattWriteQueue {
 public:
  enum class Result { START, QUEUED, FULL };

  /**
   * Reserves an immediate write or the pending command slot.
   *
   * @param packet nonempty packet to submit.
   * @param mode requested send mode.
   * @param deadline latest time to promote a waiting command.
   * @return action for the caller holding the transport lock.
   */
  Result Submit(std::span<const uint8_t> packet, BluetoothPacketSendMode mode,
                std::chrono::steady_clock::time_point deadline =
                    (std::chrono::steady_clock::time_point::max)()) {
    if (!m_inFlight) {
      m_inFlight = mode;
      return Result::START;
    }
    if (mode == BluetoothPacketSendMode::QUEUED &&
        m_inFlight == BluetoothPacketSendMode::BEST_EFFORT &&
        m_pending.empty()) {
      m_pending.assign(packet.begin(), packet.end());
      m_deadline = deadline;
      return Result::QUEUED;
    }
    return Result::FULL;
  }

  /**
   * Completes the active write and promotes any pending command.
   *
   * @param deadline receives the deadline of a promoted command.
   * @return command to start, or an empty vector if the queue is idle.
   */
  std::vector<uint8_t> Complete(
      std::chrono::steady_clock::time_point* deadline = nullptr) {
    if (m_pending.empty() || std::chrono::steady_clock::now() >= m_deadline) {
      m_pending.clear();
      m_inFlight.reset();
      return {};
    }
    m_inFlight = BluetoothPacketSendMode::QUEUED;
    if (deadline) {
      *deadline = m_deadline;
    }
    return std::exchange(m_pending, {});
  }

 private:
  std::optional<BluetoothPacketSendMode> m_inFlight;
  std::vector<uint8_t> m_pending;
  std::chrono::steady_clock::time_point m_deadline;
};

}  // namespace wpi::net::detail
