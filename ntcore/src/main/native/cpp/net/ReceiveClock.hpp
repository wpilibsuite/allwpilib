// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <numeric>

#include "wpi/util/MathExtras.hpp"

namespace wpi::tsp {

/** Maps Linux realtime packet timestamps into the local NT clock domain. */
class ReceiveClock {
 public:
  struct Reading {
    int64_t before;    // Default steady clock
    int64_t now;       // NT clock at receive
    int64_t realtime;  // System clock
    int64_t after;     // Default steady clock

    /** @return True if the clock reads are close enough to pair. */
    bool IsTimely() const { return after - before <= MAX_SKEW; }
  };

  /**
   * Establish the mapping before the first packet arrives.
   *
   * @param initial Clock readings taken when starting the receiver.
   */
  explicit ReceiveClock(Reading initial) { Convert(0, initial); }

  /**
   * Convert a receive timestamp, falling back to callback time if the clocks
   * cannot be correlated reliably.
   *
   * @param timestamp Kernel receive time in nanoseconds since the Unix epoch.
   * @param reading Clock readings taken immediately after recvmsg().
   * @return Local NT receive time in nanoseconds.
   */
  int64_t Convert(int64_t timestamp, Reading reading) {
    auto [before, now, realtime, after] = reading;
    // A simulated or overridden NT clock need not track the steady clock.
    // Preemption during the cross-clock reading also spoils the mapping.
    if (before < 0 || now < before || now > after || realtime <= 0 ||
        !reading.IsTimely()) {
      m_validSince = 0;
      return now;
    }

    auto steady = std::midpoint(now, after);
    auto offset = realtime - steady;
    int64_t change;
    if (!m_validSince || wpi::util::SubOverflow(offset, m_offset, change) ||
        change < -MAX_SKEW || change > MAX_SKEW) {
      // A wall clock step can strand queued packets in the previous epoch.
      m_validSince = realtime;
      m_offset = offset;
      return now;
    }
    m_offset = offset;

    if (timestamp < m_validSince || timestamp > realtime) {
      return now;
    }
    auto age = realtime - timestamp;
    if (age > MAX_AGE || age > steady) {
      return now;
    }
    auto received = steady - age;
    return received <= now ? received : now;
  }

 private:
  static constexpr int64_t MAX_SKEW = 10'000;      // 10 us
  static constexpr int64_t MAX_AGE = 100'000'000;  // 100 ms
  int64_t m_offset = 0;
  int64_t m_validSince = 0;
};

}  // namespace wpi::tsp
