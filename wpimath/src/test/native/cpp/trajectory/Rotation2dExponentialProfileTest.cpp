// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/trajectory/Rotation2dExponentialProfile.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>

#include <catch2/catch_test_macros.hpp>

#include "wpi/math/TestAssertions.hpp"
#include "wpi/math/controller/SimpleMotorFeedforward.hpp"
#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/trajectory/ExponentialProfile.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_acceleration.hpp"
#include "wpi/units/angular_velocity.hpp"
#include "wpi/units/math.hpp"
#include "wpi/units/time.hpp"
#include "wpi/units/voltage.hpp"

using wpi::math::Rotation2d;
using wpi::math::Rotation2dExponentialProfile;
using LinearProfile =
    wpi::math::ExponentialProfile<wpi::units::radian, wpi::units::volt>;

static constexpr auto DT = 10_ms;
static constexpr auto kV = 1_V / 1_rad_per_s;
static constexpr auto kA = 0.5_V / 1_rad_per_s_sq;

/**
 * Runs the profile as a reference filter, regenerating it from the previous
 * sample every DT, and returns the number of steps until the goal is reached.
 *
 * @param velocitySign The required sign of the velocity throughout, or 0 for no
 *     requirement.
 */
static int Run(const Rotation2dExponentialProfile::Constraints& constraints,
               Rotation2dExponentialProfile::State state,
               const Rotation2dExponentialProfile::State& goal,
               double velocitySign) {
  wpi::math::SimpleMotorFeedforward<wpi::units::radian> feedforward{0_V, kV, kA,
                                                                    DT};

  for (int i = 0; i < 10000; ++i) {
    if (state == goal) {
      return i;
    }

    auto sample =
        Rotation2dExponentialProfile::Generate(constraints, state, goal)
            .SampleAt(DT);
    Rotation2dExponentialProfile::State next{sample.position, sample.velocity};

    // Every step must be feasible under the input limit
    CHECK(wpi::units::math::abs(feedforward.Calculate(
              state.velocity, next.velocity)) <= constraints.maxInput + 1e-9_V);

    if (velocitySign != 0.0) {
      CHECK(next.velocity.value() * velocitySign >= -1e-10);
    }

    state = next;
  }

  FAIL("Profile never reached the goal");
  return -1;
}

TEST_CASE("Rotation2dExponentialProfileTest CrossesWrapPoint", "[wpimath]") {
  Rotation2dExponentialProfile::Constraints constraints{12_V, kV, kA};
  Rotation2dExponentialProfile::State current{170_deg, 0_rad_per_s};
  Rotation2dExponentialProfile::State goal{-170_deg, 0_rad_per_s};

  auto profile =
      Rotation2dExponentialProfile::Generate(constraints, current, goal);

  // The short way is +20° through 180°, not -340° through 0°
  auto linear =
      LinearProfile::Generate(constraints, {0_rad, 0_rad_per_s},
                              {wpi::units::radian_t{20_deg}, 0_rad_per_s});
  CHECK_UNITS_NEAR(linear.Duration(), profile.Duration(), 1e-12_s);

  // The positive direction is taken the whole way
  Run(constraints, current, goal, 1.0);
}

TEST_CASE("Rotation2dExponentialProfileTest ContinuesForwardWhenFaster",
          "[wpimath]") {
  // Moving near max velocity toward a goal 170° behind. Stopping and reversing
  // takes longer than continuing forward 190°.
  Rotation2dExponentialProfile::Constraints constraints{12_V, kV, kA};
  Rotation2dExponentialProfile::State current{0_deg, 11_rad_per_s};
  Rotation2dExponentialProfile::State goal{-170_deg, 0_rad_per_s};

  auto profile =
      Rotation2dExponentialProfile::Generate(constraints, current, goal);

  const LinearProfile::State start{0_rad, 11_rad_per_s};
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

TEST_CASE("Rotation2dExponentialProfileTest PrefersPositiveDirectionOnTie",
          "[wpimath]") {
  Rotation2dExponentialProfile::Constraints constraints{12_V, kV, kA};
  Rotation2dExponentialProfile::State current{0_deg, 0_rad_per_s};
  Rotation2dExponentialProfile::State goal{Rotation2d{std::numbers::pi * 1_rad},
                                           0_rad_per_s};

  auto profile =
      Rotation2dExponentialProfile::Generate(constraints, current, goal);
  CHECK(profile.SampleAt(0.1_s).velocity > 0_rad_per_s);
}

TEST_CASE("Rotation2dExponentialProfileTest MatchesLinearProfileOnCircle",
          "[wpimath]") {
  Rotation2dExponentialProfile::Constraints constraints{12_V, kV, kA};
  Rotation2dExponentialProfile::State current{150_deg, 2_rad_per_s};
  Rotation2dExponentialProfile::State goal{-120_deg, -1_rad_per_s};

  auto profile =
      Rotation2dExponentialProfile::Generate(constraints, current, goal);
  auto linear =
      LinearProfile::Generate(constraints, {0_rad, 2_rad_per_s},
                              {wpi::units::radian_t{90_deg}, -1_rad_per_s});
  CHECK_UNITS_NEAR(linear.Duration(), profile.Duration(), 1e-12_s);

  for (auto t = 0_s; t <= profile.Duration() + 0.1_s; t += 10_ms) {
    auto sample = profile.SampleAt(t);
    auto expected = linear.SampleAt(t);
    CHECK_UNITS_NEAR(
        0_rad,
        (current.position.RotateBy(expected.position) - sample.position)
            .Radians(),
        1e-12_rad);
    CHECK_UNITS_NEAR(expected.velocity, sample.velocity, 1e-12_rad_per_s);
    CHECK_UNITS_NEAR(expected.acceleration, sample.acceleration,
                     1e-12_rad_per_s_sq);
    CHECK(expected.input == sample.input);
  }

  // The end is exactly the goal angle
  CHECK(profile.SampleAt(profile.Duration() + 1_s).position == goal.position);
}

TEST_CASE("Rotation2dExponentialProfileTest UnreachableGoalVelocity",
          "[wpimath]") {
  Rotation2dExponentialProfile::Constraints constraints{12_V, kV, kA};
  Rotation2dExponentialProfile::State current{0_deg, 0_rad_per_s};
  Rotation2dExponentialProfile::State goal{90_deg, constraints.MaxVelocity()};

  // The ramp distance to the max velocity is infinite, so the profile falls
  // back to the shortest way around instead of producing NaN positions
  auto profile =
      Rotation2dExponentialProfile::Generate(constraints, current, goal);
  for (const auto& sample : profile.Samples()) {
    CHECK(std::isfinite(sample.position.Radians().value()));
  }
  CHECK(profile.Samples().back().position == goal.position);
}

TEST_CASE("Rotation2dExponentialProfileTest ChoosesFastestBranch",
          "[wpimath]") {
  std::mt19937 generator{8611};
  std::uniform_real_distribution<double> unit{0.0, 1.0};

  for (int i = 0; i < 10000; ++i) {
    auto constraints = Rotation2dExponentialProfile::Constraints{
        12_V, (0.1 + 2.0 * unit(generator)) * kV,
        (0.02 + unit(generator)) * kA};
    double maxVelocity = constraints.MaxVelocity().value();

    // Include current velocities above the max velocity. Goal velocities must
    // be below it to be reachable.
    double currentVelocity = maxVelocity * (2.4 * unit(generator) - 1.2);
    double goalVelocity = maxVelocity * (1.98 * unit(generator) - 0.99);
    double currentAngle =
        2.0 * std::numbers::pi * unit(generator) - std::numbers::pi;
    double goalAngle =
        2.0 * std::numbers::pi * unit(generator) - std::numbers::pi;

    auto profile = Rotation2dExponentialProfile::Generate(
        constraints, {currentAngle * 1_rad, currentVelocity * 1_rad_per_s},
        {goalAngle * 1_rad, goalVelocity * 1_rad_per_s});

    // Fast mechanisms can travel many turns while changing velocity, so search
    // the turns around the displacement that only changes velocity from v_i to
    // v_t at full input rather than around the current angle
    double A = constraints.A.value();
    double B = constraints.B.value();
    double u = std::copysign(constraints.maxInput.value(),
                             goalVelocity - currentVelocity);
    double velocityChangeDistance = (goalVelocity - currentVelocity) / A -
                                    B * u / (A * A) *
                                        std::log((A * goalVelocity + B * u) /
                                                 (A * currentVelocity + B * u));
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
