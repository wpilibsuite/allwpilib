// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/trajectory/Rotation2dTrapezoidProfile.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/TrapezoidProfile.hpp"
#include "wpi/math/trajectory/detail/WrappedProfile.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/math.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi::math;

// The numbered equations in comments below refer to the TrapezoidProfile
// derivation in wpimath/docs/TrapezoidProfile/TrapezoidProfile.md.

Rotation2dTrapezoidProfile::Rotation2dTrapezoidProfile(
    std::vector<Sample> samples)
    : Trajectory<Sample>{std::move(samples)} {
  static int instances = 0;
  ++instances;
  wpi::util::ReportUsage("Rotation2dTrapezoidProfile",
                         std::to_string(instances));
}

Rotation2dTrapezoidProfile::Sample Rotation2dTrapezoidProfile::Interpolate(
    const Sample& start, const Sample& end, double t) const {
  if (t <= 0.0) {
    return start;
  } else if (t >= 1.0) {
    return end;
  }

  const wpi::units::second_t dt = t * (end.time - start.time);

  // v = v_i + at   (1)
  Velocity_t velocity = start.velocity + start.acceleration * dt;
  // Δθ = v_i t + at² / 2   (2)
  wpi::units::radian_t displacement =
      start.velocity * dt + start.acceleration / 2.0 * dt * dt;

  return Sample{start.time + dt, start.position.RotateBy(displacement),
                velocity, start.acceleration};
}

Rotation2dTrapezoidProfile Rotation2dTrapezoidProfile::Generate(
    const Constraints& constraints, const State& current, const State& goal) {
  using LinearProfile = TrapezoidProfile<wpi::units::radian>;

  // The ramp distance is the threshold displacement d from equation (9): the
  // distance covered while ramping from v_i to v_t at maximum acceleration.
  //
  // d = |v_t - v_i|(v_t + v_i) / (2 a_m)   (9)
  Velocity_t goalVelocity = std::clamp(goal.velocity, -constraints.maxVelocity,
                                       constraints.maxVelocity);
  wpi::units::radian_t d =
      wpi::units::math::abs(goalVelocity - current.velocity) *
      (goalVelocity + current.velocity) / (2.0 * constraints.maxAcceleration);

  const LinearProfile::State start{0_rad, current.velocity};
  return Rotation2dTrapezoidProfile{detail::GenerateWrappedProfile(
      current.position, goal.position, d,
      [&](wpi::units::radian_t displacement) {
        return LinearProfile::Generate(constraints, start,
                                       {displacement, goal.velocity});
      },
      [](const LinearProfile::Sample& sample, const Rotation2d& position) {
        return Sample{sample.time, position, sample.velocity,
                      sample.acceleration};
      })};
}
