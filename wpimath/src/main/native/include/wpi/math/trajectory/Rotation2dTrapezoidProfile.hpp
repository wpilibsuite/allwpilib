// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <vector>

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/Rotation2dTrapezoidProfileSample.hpp"
#include "wpi/math/trajectory/Trajectory.hpp"
#include "wpi/math/trajectory/TrapezoidProfile.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::math {

/**
 * A trajectory that follows a trapezoid-shaped velocity profile between two
 * rotations.
 *
 * Use this for mechanisms that can rotate freely in either direction, like a
 * swerve module's steering or a drivetrain's heading. The profile goes
 * whichever way around reaches the goal soonest. That's usually the shorter
 * way, but a mechanism spinning quickly away from its goal may get there sooner
 * by continuing around than by stopping and reversing.
 *
 * For mechanisms with limited travel, like an arm with hard stops, use
 * TrapezoidProfile instead so the profile never tries to pass through the
 * limits.
 *
 * To compute feedback on the circle, use the rotation difference as the error,
 * e.g. `feedback.Calculate(0.0, (sample.position - measurement).Radians())`, or
 * use a PIDController with continuous input enabled over [-π, π].
 */
class WPILIB_DLLEXPORT Rotation2dTrapezoidProfile
    : public Trajectory<Rotation2dTrapezoidProfileSample> {
 public:
  using Constraints = TrapezoidProfileConstraints<wpi::units::radian>;
  using Sample = Rotation2dTrapezoidProfileSample;
  using Velocity_t = Sample::Velocity_t;
  using Acceleration_t = Sample::Acceleration_t;

  /**
   * Profile state.
   */
  class State {
   public:
    /// The angular position at this state.
    Rotation2d position;

    /// The angular velocity at this state.
    Velocity_t velocity{0};

    constexpr bool operator==(const State&) const = default;
  };

  /**
   * Interpolates between two samples along the profile.
   *
   * The profile's samples are its phase transitions, so the acceleration is
   * constant between consecutive samples. The start sample's state is
   * integrated forward using its acceleration, so the result lies exactly on
   * the profile.
   *
   * @param start The starting sample.
   * @param end The ending sample.
   * @param t The interpolation parameter between 0 and 1.
   * @return The interpolated sample.
   */
  Sample Interpolate(const Sample& start, const Sample& end,
                     double t) const final;

  /**
   * Generates a profile from the current state to the goal state.
   *
   * The trajectory starts at the current state at t = 0 and ends at the goal
   * state once the profile completes. Sampling past the end of the trajectory
   * returns the goal state. Of all the ways around the circle to the goal, the
   * one that completes soonest is chosen.
   *
   * @param constraints The constraints on the profile, like maximum velocity.
   * @param current The current state.
   * @param goal The desired state when the profile is complete.
   * @return The trajectory from the current state to the goal state.
   */
  static Rotation2dTrapezoidProfile Generate(const Constraints& constraints,
                                             const State& current,
                                             const State& goal);

 private:
  explicit Rotation2dTrapezoidProfile(std::vector<Sample> samples);
};

}  // namespace wpi::math
