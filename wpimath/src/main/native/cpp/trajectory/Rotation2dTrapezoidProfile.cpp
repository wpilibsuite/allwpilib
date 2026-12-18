// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/trajectory/Rotation2dTrapezoidProfile.hpp"

#include <algorithm>
#include <cstddef>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/TrapezoidProfile.hpp"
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
  constexpr wpi::units::radian_t kTurn{2.0 * std::numbers::pi};

  // TrapezoidProfile moves along a line, but rotations live on a circle
  // (SO(2)). The logarithm of the rotation from the current angle to the goal
  // angle gives a displacement in radians, which a TrapezoidProfile can follow.
  // Each of its samples is then mapped back onto the circle with the
  // exponential, composed with the current angle, so sampled positions are
  // always valid rotations and never need wrapping.
  //
  // Principal logarithm of the rotation from the current angle to the goal
  // angle, in (-π, π]
  wpi::units::radian_t principal = (goal.position - current.position).Radians();

  // Every principal + 2πk reaches the goal, so pick whichever finishes soonest.
  //
  // The threshold displacement d from equation (9) is the distance covered
  // while ramping from v_i to v_t at maximum acceleration. No profile can
  // finish sooner than that ramp, since the velocity has to change by
  // |v_t - v_i| either way. Reaching a goal past d means covering the extra
  // distance on top of the ramp, and reaching a goal short of d means
  // overshooting and coming back, so the farther the goal is from d in either
  // direction, the longer the profile takes. The fastest displacement is
  // therefore one of the two on either side of d.
  //
  // d = |v_t - v_i|(v_t + v_i) / (2 a_m)   (9)
  Velocity_t goalVelocity = std::clamp(goal.velocity, -constraints.maxVelocity,
                                       constraints.maxVelocity);
  wpi::units::radian_t d =
      wpi::units::math::abs(goalVelocity - current.velocity) *
      (goalVelocity + current.velocity) / (2.0 * constraints.maxAcceleration);
  wpi::units::radian_t below =
      principal + kTurn * wpi::units::math::floor((d - principal) / kTurn);
  wpi::units::radian_t above = below + kTurn;

  const LinearProfile::State start{0_rad, current.velocity};
  auto belowProfile =
      LinearProfile::Generate(constraints, start, {below, goal.velocity});
  auto aboveProfile =
      LinearProfile::Generate(constraints, start, {above, goal.velocity});

  // Break ties toward the smaller turn, then toward the positive direction, so
  // the choice is deterministic
  bool preferAbove =
      wpi::units::math::abs(above) <= wpi::units::math::abs(below);
  const LinearProfile* profile;
  if (aboveProfile.Duration() < belowProfile.Duration()) {
    profile = &aboveProfile;
  } else if (belowProfile.Duration() < aboveProfile.Duration()) {
    profile = &belowProfile;
  } else {
    profile = preferAbove ? &aboveProfile : &belowProfile;
  }

  // Map each displacement back onto the circle relative to the current angle
  const auto& linearSamples = profile->Samples();
  std::vector<Sample> samples;
  samples.reserve(linearSamples.size());
  for (size_t i = 0; i + 1 < linearSamples.size(); ++i) {
    const auto& sample = linearSamples[i];
    samples.emplace_back(sample.time,
                         current.position.RotateBy(sample.position),
                         sample.velocity, sample.acceleration);
  }

  // Use the goal angle directly for the last sample to avoid accumulating
  // floating point error
  const auto& last = linearSamples.back();
  samples.emplace_back(last.time, goal.position, last.velocity,
                       last.acceleration);

  return Rotation2dTrapezoidProfile{std::move(samples)};
}
