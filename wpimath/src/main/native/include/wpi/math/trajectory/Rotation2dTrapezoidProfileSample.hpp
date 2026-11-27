// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/TrapezoidProfileSample.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/time.hpp"

namespace wpi::math {

/**
 * Represents a single sample in a Rotation2d trapezoid profile trajectory.
 */
class Rotation2dTrapezoidProfileSample {
 public:
  using Velocity_t = TrapezoidProfileSample<wpi::units::radian>::Velocity_t;
  using Acceleration_t =
      TrapezoidProfileSample<wpi::units::radian>::Acceleration_t;

  /// The time of the sample relative to the profile start.
  wpi::units::second_t time = 0_s;

  /// The angular position at this sample.
  Rotation2d position;

  /// The angular velocity at this sample.
  Velocity_t velocity{0};

  /// The angular acceleration at this sample.
  Acceleration_t acceleration{0};

  /**
   * Constructs a default Rotation2dTrapezoidProfileSample with all zero values.
   */
  constexpr Rotation2dTrapezoidProfileSample() = default;

  /**
   * Constructs a Rotation2dTrapezoidProfileSample.
   *
   * @param time The time of the sample relative to the profile start.
   * @param position The angular position at this sample.
   * @param velocity The angular velocity at this sample.
   * @param acceleration The angular acceleration at this sample.
   */
  constexpr Rotation2dTrapezoidProfileSample(wpi::units::second_t time,
                                             const Rotation2d& position,
                                             Velocity_t velocity,
                                             Acceleration_t acceleration)
      : time{time},
        position{position},
        velocity{velocity},
        acceleration{acceleration} {}

  /**
   * Checks equality between this Rotation2dTrapezoidProfileSample and another.
   *
   * @return True if the samples are equal.
   */
  constexpr bool operator==(const Rotation2dTrapezoidProfileSample&) const =
      default;
};

}  // namespace wpi::math
