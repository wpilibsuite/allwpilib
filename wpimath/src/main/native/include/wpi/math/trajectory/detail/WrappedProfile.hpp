// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <functional>
#include <numbers>
#include <ranges>
#include <type_traits>
#include <vector>

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/math.hpp"

namespace wpi::math::detail {

/**
 * Generates the samples of a profile between two rotations by following a
 * linear profile along whichever way around the circle reaches the goal
 * soonest.
 *
 * Linear profiles move along a line, but rotations live on a circle (SO(2)).
 * The logarithm of the rotation from the current angle to the goal angle gives
 * a displacement in radians, which a linear profile can follow. Each of its
 * samples is then mapped back onto the circle with the exponential, composed
 * with the current angle, so sampled positions are always valid rotations and
 * never need wrapping.
 *
 * Every principal logarithm + 2πk reaches the goal. No profile can finish
 * sooner than the ramp from the current velocity to the goal velocity, since
 * the velocity has to change either way. Reaching a goal past the ramp distance
 * means covering the extra distance on top of the ramp, and reaching a goal
 * short of it means overshooting and coming back, so the farther the goal is
 * from the ramp distance in either direction, the longer the profile takes. The
 * fastest displacement is therefore one of the two on either side of the ramp
 * distance, and both are generated to pick between them.
 *
 * @param current The current angle.
 * @param goal The goal angle.
 * @param rampDistance The signed displacement covered while changing from the
 *     current velocity to the goal velocity as fast as the constraints allow.
 * @param generate Generates the linear profile from zero displacement to the
 *     given displacement in radians.
 * @param makeSample Makes a rotation profile sample from a linear profile
 *     sample and the angle it maps to on the circle.
 * @return The rotation profile's samples.
 */
template <typename Generate, typename MakeSample>
auto GenerateWrappedProfile(const Rotation2d& current, const Rotation2d& goal,
                            wpi::units::radian_t rampDistance,
                            Generate&& generate, MakeSample&& makeSample) {
  using LinearProfile = std::remove_cvref_t<
      std::invoke_result_t<Generate&, wpi::units::radian_t>>;
  using LinearSample = std::ranges::range_value_t<
      decltype(std::declval<const LinearProfile&>().Samples())>;
  using Sample =
      std::remove_cvref_t<std::invoke_result_t<MakeSample&, const LinearSample&,
                                               const Rotation2d&>>;

  constexpr wpi::units::radian_t kTurn{2.0 * std::numbers::pi};

  // Principal logarithm of the rotation from the current angle to the goal
  // angle, in (-π, π]
  wpi::units::radian_t principal = (goal - current).Radians();

  wpi::units::radian_t below =
      principal +
      kTurn * wpi::units::math::floor((rampDistance - principal) / kTurn);
  wpi::units::radian_t above = below + kTurn;

  LinearProfile belowProfile = std::invoke(generate, below);
  LinearProfile aboveProfile = std::invoke(generate, above);

  // Break ties toward the smaller turn, then toward the positive direction, so
  // the choice is deterministic
  bool useAbove;
  if (aboveProfile.Duration() != belowProfile.Duration()) {
    useAbove = aboveProfile.Duration() < belowProfile.Duration();
  } else {
    useAbove = wpi::units::math::abs(above) <= wpi::units::math::abs(below);
  }
  const LinearProfile& profile = useAbove ? aboveProfile : belowProfile;

  // Map each displacement back onto the circle relative to the current angle
  const auto& linearSamples = profile.Samples();
  std::vector<Sample> samples;
  samples.reserve(linearSamples.size());
  for (size_t i = 0; i + 1 < linearSamples.size(); ++i) {
    const auto& sample = linearSamples[i];
    samples.emplace_back(
        std::invoke(makeSample, sample, current.RotateBy(sample.position)));
  }

  // Use the goal angle directly for the last sample to avoid accumulating
  // floating point error
  samples.emplace_back(std::invoke(makeSample, linearSamples.back(), goal));

  return samples;
}

}  // namespace wpi::math::detail
