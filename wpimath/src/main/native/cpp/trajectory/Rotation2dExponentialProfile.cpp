// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/trajectory/Rotation2dExponentialProfile.hpp"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/ExponentialProfile.hpp"
#include "wpi/math/trajectory/detail/WrappedProfile.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/time.hpp"
#include "wpi/units/voltage.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi::math;

using LinearProfile = ExponentialProfile<wpi::units::radian, wpi::units::volt>;

Rotation2dExponentialProfile::Rotation2dExponentialProfile(
    const Constraints& constraints, std::vector<Sample> samples)
    : Trajectory<Sample>{std::move(samples)}, m_constraints{constraints} {
  static int instances = 0;
  ++instances;
  wpi::util::ReportUsage("Rotation2dExponentialProfile",
                         std::to_string(instances));
}

Rotation2dExponentialProfile::Sample Rotation2dExponentialProfile::Interpolate(
    const Sample& start, const Sample& end, double t) const {
  if (t <= 0.0) {
    return start;
  } else if (t >= 1.0) {
    return end;
  }

  const wpi::units::second_t dt = t * (end.time - start.time);
  const Input_t u = start.input;

  // Integrate the displacement along the line, then map it onto the circle
  const LinearProfile::State initial{0_rad, start.velocity};
  wpi::units::radian_t displacement =
      LinearProfile::ComputeDistanceFromTime(m_constraints, dt, u, initial);
  Velocity_t velocity =
      LinearProfile::ComputeVelocityFromTime(m_constraints, dt, u, initial);

  return Sample{start.time + dt, start.position.RotateBy(displacement),
                velocity,
                LinearProfile::AccelerationAt(m_constraints, velocity, u), u};
}

Rotation2dExponentialProfile Rotation2dExponentialProfile::Generate(
    const Constraints& constraints, const State& current, const State& goal) {
  // The ramp distance is the distance covered while changing from v_i to v_t
  // as fast as possible, which is at full input toward v_t.
  wpi::units::radian_t rampDistance = 0_rad;
  if (goal.velocity != current.velocity) {
    Input_t u = goal.velocity > current.velocity ? constraints.maxInput
                                                 : -constraints.maxInput;
    rampDistance = LinearProfile::ComputeDistanceFromVelocity(
        constraints, goal.velocity, u, {0_rad, current.velocity});

    // A goal velocity at or past the max velocity can't be reached, so the
    // ramp distance isn't finite. Fall back to the shortest way around rather
    // than propagating NaN.
    if (!std::isfinite(rampDistance.value())) {
      rampDistance = 0_rad;
    }
  }

  const LinearProfile::State start{0_rad, current.velocity};
  return Rotation2dExponentialProfile{
      constraints,
      detail::GenerateWrappedProfile(
          current.position, goal.position, rampDistance,
          [&](wpi::units::radian_t displacement) {
            return LinearProfile::Generate(constraints, start,
                                           {displacement, goal.velocity});
          },
          [](const LinearProfile::Sample& sample, const Rotation2d& position) {
            return Sample{sample.time, position, sample.velocity,
                          sample.acceleration, sample.input};
          })};
}
