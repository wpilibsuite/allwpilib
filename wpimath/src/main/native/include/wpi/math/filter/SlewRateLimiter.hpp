// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <string>

#include "wpi/math/util/MathShared.hpp"
#include "wpi/units/base.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/UsageReporting.hpp"

namespace wpi::math {
namespace detail {
WPILIB_DLLEXPORT
int IncrementAndGetSlewRateLimiterInstances();
}  // namespace detail

/**
 * A class that limits the rate of change of an input value.  Useful for
 * implementing voltage, setpoint, and/or output ramps.  A slew-rate limit
 * is most appropriate when the quantity being controlled is a velocity or
 * a voltage; when controlling a position, consider using a TrapezoidProfile
 * instead.
 *
 * @see TrapezoidProfile
 */
template <class Unit>
class SlewRateLimiter {
 public:
  using Unit_t = wpi::units::unit_t<Unit>;
  using Rate =
      wpi::units::compound_unit<Unit, wpi::units::inverse<wpi::units::seconds>>;
  using Rate_t = wpi::units::unit_t<Rate>;

  /**
   * Creates a new SlewRateLimiter with the given positive and negative rate
   * limits and initial value.
   *
   * @param positiveRateLimit The rate-of-change limit in the positive
   *                          direction, in units per second. This is expected
   *                          to be positive.
   * @param negativeRateLimit The rate-of-change limit in the negative
   *                          direction, in units per second. This is expected
   *                          to be negative.
   * @param initialValue The initial value of the input.
   */
  SlewRateLimiter(Rate_t positiveRateLimit, Rate_t negativeRateLimit,
                  Unit_t initialValue = Unit_t{0})
      : m_positiveRateLimit{positiveRateLimit},
        m_negativeRateLimit{negativeRateLimit},
        m_prevVal{initialValue},
        m_prevTime{wpi::math::MathSharedStore::GetTimestamp()} {
    int instances = detail::IncrementAndGetSlewRateLimiterInstances();
    wpi::util::ReportUsage("SlewRateLimiter", std::to_string(instances));
  }

  /**
   * Creates a new SlewRateLimiter with the given positive rate limit and
   * negative rate limit of -rateLimit.
   *
   * @param rateLimit The rate-of-change limit.
   */
  explicit SlewRateLimiter(Rate_t rateLimit)
      : SlewRateLimiter(rateLimit, -rateLimit) {}

  /**
   * Filters the input to limit its slew rate.
   *
   * @param input The input value whose slew rate is to be limited.
   * @return The filtered value, which will not change faster than the slew
   * rate.
   */
  Unit_t Calculate(Unit_t input) {
    wpi::units::second_t currentTime =
        wpi::math::MathSharedStore::GetTimestamp();
    wpi::units::second_t elapsedTime = currentTime - m_prevTime;
    m_prevVal +=
        std::clamp(input - m_prevVal, m_negativeRateLimit * elapsedTime,
                   m_positiveRateLimit * elapsedTime);
    m_prevTime = currentTime;
    return m_prevVal;
  }

  /**
   * Returns the value last calculated by the SlewRateLimiter.
   *
   * @return The last value.
   */
  Unit_t LastValue() const { return m_prevVal; }

  /**
   * Resets the slew rate limiter to the specified value; ignores the rate limit
   * when doing so.
   *
   * @param value The value to reset to.
   */
  void Reset(Unit_t value) {
    m_prevVal = value;
    m_prevTime = wpi::math::MathSharedStore::GetTimestamp();
  }

  /**
   * Sets the rate-of-change limit to the given positive and negative rate
   * limits.
   *
   * @param positiveRateLimit The rate-of-change limit in the positive
   * direction, in units per second. This is expected to be positive.
   * @param negativeRateLimit The rate-of-change limit in the negative
   * direction, in units per second. This is expected to be negative.
   */
  void SetLimit(Rate_t positiveRateLimit, Rate_t negativeRateLimit) {
    m_positiveRateLimit = positiveRateLimit;
    m_negativeRateLimit = negativeRateLimit;
  }

  /**
   * Sets the rate-of-change limit to the given positive rate limit and negative
   * rate limit of -rateLimit.
   *
   * @param rateLimit The rate-of-change limit in both directions, in units per
   * second. This is expected to be positive.
   */
  void SetLimit(Rate_t rateLimit) {
    m_positiveRateLimit = rateLimit;
    m_negativeRateLimit = -rateLimit;
  }

 private:
  Rate_t m_positiveRateLimit;
  Rate_t m_negativeRateLimit;
  Unit_t m_prevVal;
  wpi::units::second_t m_prevTime;
};
}  // namespace wpi::math
