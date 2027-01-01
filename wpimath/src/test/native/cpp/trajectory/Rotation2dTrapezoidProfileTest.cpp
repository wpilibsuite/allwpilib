// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/trajectory/Rotation2dTrapezoidProfile.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>

#include <catch2/catch_test_macros.hpp>

#include "wpi/math/TestAssertions.hpp"
#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/TrapezoidProfile.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_acceleration.hpp"
#include "wpi/units/angular_velocity.hpp"
#include "wpi/units/math.hpp"
#include "wpi/units/time.hpp"

using wpi::math::Rotation2d;
using wpi::math::Rotation2dTrapezoidProfile;
using LinearProfile = wpi::math::TrapezoidProfile<wpi::units::radian>;

static constexpr auto DT = 10_ms;

/**
 * Runs the profile as a reference filter, regenerating it from the previous
 * sample every DT, and returns the number of steps until the goal is reached.
 *
 * @param velocitySign The required sign of the velocity throughout, or 0 for no
 *     requirement.
 */
static int Run(const Rotation2dTrapezoidProfile::Constraints& constraints,
               Rotation2dTrapezoidProfile::State state,
               const Rotation2dTrapezoidProfile::State& goal,
               double velocitySign) {
  for (int i = 0; i < 10000; ++i) {
    if (state == goal) {
      return i;
    }

    auto sample = Rotation2dTrapezoidProfile::Generate(constraints, state, goal)
                      .SampleAt(DT);
    Rotation2dTrapezoidProfile::State next{sample.position, sample.velocity};

    // Every step must be feasible under the acceleration limit
    CHECK(wpi::units::math::abs(next.velocity - state.velocity).value() <=
          (constraints.maxAcceleration * DT).value() + 1e-10);

    if (velocitySign != 0.0) {
      CHECK(next.velocity.value() * velocitySign >= -1e-10);
    }

    state = next;
  }

  FAIL("Profile never reached the goal");
  return -1;
}

TEST_CASE("Rotation2dTrapezoidProfileTest CrossesWrapPoint", "[wpimath]") {
  Rotation2dTrapezoidProfile::Constraints constraints{1_rad_per_s,
                                                      1_rad_per_s_sq};
  Rotation2dTrapezoidProfile::State current{170_deg, 0_rad_per_s};
  Rotation2dTrapezoidProfile::State goal{-170_deg, 0_rad_per_s};

  auto profile =
      Rotation2dTrapezoidProfile::Generate(constraints, current, goal);

  // The short way is +20° through 180°, not -340° through 0°
  auto linear =
      LinearProfile::Generate(constraints, {0_rad, 0_rad_per_s},
                              {wpi::units::radian_t{20_deg}, 0_rad_per_s});
  CHECK_UNITS_NEAR(linear.Duration(), profile.Duration(), 1e-12_s);

  // The positive direction is taken the whole way
  Run(constraints, current, goal, 1.0);
}

TEST_CASE("Rotation2dTrapezoidProfileTest ContinuesForwardWhenFaster",
          "[wpimath]") {
  // Moving at max velocity toward a goal 170° behind. Stopping and reversing
  // takes about 5.5 s, while continuing forward 190° takes about 3.8 s.
  Rotation2dTrapezoidProfile::Constraints constraints{1_rad_per_s,
                                                      1_rad_per_s_sq};
  Rotation2dTrapezoidProfile::State current{0_deg, 1_rad_per_s};
  Rotation2dTrapezoidProfile::State goal{-170_deg, 0_rad_per_s};

  auto profile =
      Rotation2dTrapezoidProfile::Generate(constraints, current, goal);

  const LinearProfile::State start{0_rad, 1_rad_per_s};
  auto forward = LinearProfile::Generate(
      constraints, start, {wpi::units::radian_t{190_deg}, 0_rad_per_s});
  auto reverse = LinearProfile::Generate(
      constraints, start, {wpi::units::radian_t{-170_deg}, 0_rad_per_s});
  CHECK(forward.Duration() < reverse.Duration());
  CHECK_UNITS_NEAR(forward.Duration(), profile.Duration(), 1e-12_s);

  // Regenerating every step keeps choosing the forward branch, so the mechanism
  // never reverses and arrives when the first profile said it would
  int steps = Run(constraints, current, goal, 1.0);
  CHECK_UNITS_NEAR(profile.Duration(), steps * DT, 2.0 * DT);
}

TEST_CASE("Rotation2dTrapezoidProfileTest PrefersPositiveDirectionOnTie",
          "[wpimath]") {
  Rotation2dTrapezoidProfile::Constraints constraints{1_rad_per_s,
                                                      1_rad_per_s_sq};
  Rotation2dTrapezoidProfile::State current{0_deg, 0_rad_per_s};
  Rotation2dTrapezoidProfile::State goal{Rotation2d{std::numbers::pi * 1_rad},
                                         0_rad_per_s};

  auto profile =
      Rotation2dTrapezoidProfile::Generate(constraints, current, goal);
  CHECK(profile.SampleAt(0.1_s).velocity > 0_rad_per_s);
}

TEST_CASE("Rotation2dTrapezoidProfileTest MatchesLinearProfileOnCircle",
          "[wpimath]") {
  Rotation2dTrapezoidProfile::Constraints constraints{2_rad_per_s,
                                                      3_rad_per_s_sq};
  Rotation2dTrapezoidProfile::State current{150_deg, 0.5_rad_per_s};
  Rotation2dTrapezoidProfile::State goal{-120_deg, -0.25_rad_per_s};

  auto profile =
      Rotation2dTrapezoidProfile::Generate(constraints, current, goal);
  auto linear =
      LinearProfile::Generate(constraints, {0_rad, 0.5_rad_per_s},
                              {wpi::units::radian_t{90_deg}, -0.25_rad_per_s});
  CHECK_UNITS_NEAR(linear.Duration(), profile.Duration(), 1e-12_s);

  for (auto t = 0_s; t <= profile.Duration() + 0.1_s; t += 50_ms) {
    auto sample = profile.SampleAt(t);
    auto expected = linear.SampleAt(t);
    CHECK(current.position.RotateBy(expected.position) == sample.position);
    CHECK_UNITS_NEAR(expected.velocity, sample.velocity, 1e-12_rad_per_s);
    CHECK_UNITS_NEAR(expected.acceleration, sample.acceleration,
                     1e-12_rad_per_s_sq);
  }

  // The end is exactly the goal angle
  CHECK(profile.SampleAt(profile.Duration() + 1_s).position == goal.position);
}

TEST_CASE("Rotation2dTrapezoidProfileTest ChoosesFastestBranch", "[wpimath]") {
  std::mt19937 generator{8611};
  std::uniform_real_distribution<double> unit{0.0, 1.0};

  for (int i = 0; i < 10000; ++i) {
    double maxVelocity = 0.1 + 20.0 * unit(generator);
    double maxAcceleration = 0.1 + 20.0 * unit(generator);
    Rotation2dTrapezoidProfile::Constraints constraints{
        maxVelocity * 1_rad_per_s, maxAcceleration * 1_rad_per_s_sq};

    // Include current velocities above the limit and goal velocities that get
    // clamped
    double currentVelocity = maxVelocity * (5.0 * unit(generator) - 2.5);
    double goalVelocity = maxVelocity * (3.0 * unit(generator) - 1.5);
    double currentAngle =
        2.0 * std::numbers::pi * unit(generator) - std::numbers::pi;
    double goalAngle =
        2.0 * std::numbers::pi * unit(generator) - std::numbers::pi;

    auto profile = Rotation2dTrapezoidProfile::Generate(
        constraints, {currentAngle * 1_rad, currentVelocity * 1_rad_per_s},
        {goalAngle * 1_rad, goalVelocity * 1_rad_per_s});

    // Fast, weakly accelerating mechanisms can travel many turns while changing
    // velocity, so search the turns around the displacement that only changes
    // velocity from v_i to v_t rather than around the current angle. With
    // v_t = 0, that's the stopping distance.
    double clampedGoalVelocity =
        std::clamp(goalVelocity, -maxVelocity, maxVelocity);
    double velocityChangeDistance =
        std::abs(clampedGoalVelocity - currentVelocity) *
        (clampedGoalVelocity + currentVelocity) / (2.0 * maxAcceleration);
    auto center =
        std::llround((currentAngle + velocityChangeDistance - goalAngle) /
                     (2.0 * std::numbers::pi));

    double best = std::numeric_limits<double>::infinity();
    for (auto k = center - 10; k <= center + 10; ++k) {
      auto candidate = LinearProfile::Generate(
          constraints, {currentAngle * 1_rad, currentVelocity * 1_rad_per_s},
          {(goalAngle + 2.0 * std::numbers::pi * k) * 1_rad,
           goalVelocity * 1_rad_per_s});
      best = std::min(best, candidate.Duration().value());
    }

    CHECK(std::abs(best - profile.Duration().value()) <= 1e-9);
  }
}
