// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/ExponentialProfileSample.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/time.hpp"
#include "wpi/units/voltage.hpp"

namespace wpi::math {

/**
 * Represents a single sample in a Rotation2d exponential profile trajectory.
 */
class Rotation2dExponentialProfileSample {
 public:
  using Velocity_t = ExponentialProfileSample<wpi::units::radian,
                                              wpi::units::volt>::Velocity_t;
  using Acceleration_t =
      ExponentialProfileSample<wpi::units::radian,
                               wpi::units::volt>::Acceleration_t;
  using Input_t =
      ExponentialProfileSample<wpi::units::radian, wpi::units::volt>::Input_t;

  /// The time of the sample relative to the profile start.
  wpi::units::second_t time = 0_s;

  /// The angular position at this sample.
  Rotation2d position;

  /// The angular velocity at this sample.
  Velocity_t velocity{0};

  /// The angular acceleration at this sample.
  Acceleration_t acceleration{0};

  /// The input applied at this sample.
  Input_t input{0};

  /**
   * Constructs a default Rotation2dExponentialProfileSample with all zero
   * values.
   */
  constexpr Rotation2dExponentialProfileSample() = default;

  /**
   * Constructs a Rotation2dExponentialProfileSample.
   *
   * @param time The time of the sample relative to the profile start.
   * @param position The angular position at this sample.
   * @param velocity The angular velocity at this sample.
   * @param acceleration The angular acceleration at this sample.
   * @param input The input applied at this sample.
   */
  constexpr Rotation2dExponentialProfileSample(wpi::units::second_t time,
                                               const Rotation2d& position,
                                               Velocity_t velocity,
                                               Acceleration_t acceleration,
                                               Input_t input)
      : time{time},
        position{position},
        velocity{velocity},
        acceleration{acceleration},
        input{input} {}

  /**
   * Checks equality between this Rotation2dExponentialProfileSample and
   * another.
   *
   * @return True if the samples are equal.
   */
  constexpr bool operator==(const Rotation2dExponentialProfileSample&) const =
      default;
};

}  // namespace wpi::math
