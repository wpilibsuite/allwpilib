// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <chrono>

#include "wpi/util/MathExtras.hpp"

namespace wpi::tsp {

/** Maps Linux realtime packet timestamps into the local NT clock domain. */
class ReceiveClock {
 public:
  using Realtime = std::chrono::sys_time<std::chrono::nanoseconds>;

  struct Reading {
    std::chrono::nanoseconds before;  // Default steady clock
    std::chrono::nanoseconds now;     // NT clock at receive
    Realtime realtime;                // System clock
    std::chrono::nanoseconds after;   // Default steady clock

    /** @return True if the clock reads are close enough to pair. */
    bool IsTimely() const {
      return before >= std::chrono::nanoseconds::zero() && after >= before &&
             after - before <= MAX_SKEW;
    }
  };

  /**
   * Establish the mapping before the first packet arrives.
   *
   * @param initial Clock readings taken when starting the receiver.
   */
  explicit ReceiveClock(Reading initial) { Convert(Realtime{}, initial); }

  /**
   * Convert a receive timestamp, falling back to callback time if the clocks
   * cannot be correlated reliably.
   *
   * @param timestamp Kernel receive time in nanoseconds since the Unix epoch.
   * @param reading Clock readings taken immediately after recvmsg().
   * @return Local NT receive time in nanoseconds.
   */
  std::chrono::nanoseconds Convert(Realtime timestamp, Reading reading) {
    auto [before, now, realtime, after] = reading;
    // A simulated or overridden NT clock need not track the steady clock.
    // Preemption during the cross-clock reading also spoils the mapping.
    if (now < before || now > after || realtime <= Realtime{} ||
        !reading.IsTimely()) {
      m_validSince = {};
      return now;
    }

    auto steady = now + (after - now) / 2;
    auto offset = realtime.time_since_epoch() - steady;
    std::chrono::nanoseconds::rep change;
    if (m_validSince == Realtime{} ||
        wpi::util::SubOverflow(offset.count(), m_offset.count(), change) ||
        change < -MAX_SKEW.count() || change > MAX_SKEW.count()) {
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
  static constexpr std::chrono::nanoseconds MAX_SKEW =
      std::chrono::microseconds{10};
  static constexpr auto MAX_AGE = std::chrono::milliseconds{100};
  std::chrono::nanoseconds m_offset{};
  Realtime m_validSince{};
};

}  // namespace wpi::tsp
