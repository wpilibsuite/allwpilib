// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/controller/LTVUnicycleController.hpp"

#include <cstddef>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/math/geometry/Twist2d.hpp"
#include "wpi/math/trajectory/DrivetrainSplineTrajectoryGenerator.hpp"
#include "wpi/math/util/MathUtil.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/math.hpp"
#include "wpi/units/time.hpp"
#include "wpi/units/velocity.hpp"

#define CHECK_NEAR_UNITS(val1, val2, eps) \
  CHECK(wpi::units::math::abs(val1 - val2) <= eps)

static constexpr wpi::units::meter_t TOLERANCE{1 / 12.0};
static constexpr wpi::units::radian_t ANGULAR_TOLERANCE{2.0 * std::numbers::pi /
                                                        180.0};

TEST_CASE("LTVUnicycleControllerTest CostMatrixPreconditions", "[wpimath]") {
  // An infinite state tolerance gives a zero cost, which is allowed
  CHECK_NOTHROW((wpi::math::LTVUnicycleController(
      {std::numeric_limits<double>::infinity(), 0.125, 2.5}, {4.0, 4.0},
      20_ms)));

  // 1e-200 is small enough to overflow the cost matrix
  for (double tolerance :
       {0.0, std::numeric_limits<double>::quiet_NaN(), 1e-200}) {
    CHECK_THROWS_AS((wpi::math::LTVUnicycleController({tolerance, 0.125, 2.5},
                                                      {4.0, 4.0}, 20_ms)),
                    std::invalid_argument);
  }
  for (double tolerance : {0.0, std::numeric_limits<double>::quiet_NaN(),
                           1e-200, std::numeric_limits<double>::infinity()}) {
    CHECK_THROWS_AS((wpi::math::LTVUnicycleController({0.0625, 0.125, 2.5},
                                                      {4.0, tolerance}, 20_ms)),
                    std::invalid_argument);
  }
}

TEST_CASE("LTVUnicycleControllerTest ReachesReference", "[wpimath]") {
  constexpr wpi::units::second_t DT = 20_ms;

  wpi::math::LTVUnicycleController controller{
      {0.0625, 0.125, 2.5}, {4.0, 4.0}, DT};
  wpi::math::Pose2d robotPose{2.7_m, 23_m, 0_deg};

  auto waypoints = std::vector{wpi::math::Pose2d{2.75_m, 22.521_m, 0_rad},
                               wpi::math::Pose2d{24.73_m, 19.68_m, 5.846_rad}};
  auto trajectory = wpi::math::DrivetrainSplineTrajectoryGenerator::Generate(
      waypoints, {8.8_mps, 0.1_mps_sq});

  auto duration = trajectory.Duration();
  for (size_t i = 0; i < (duration / DT).value(); ++i) {
    auto state = trajectory.SampleAt(DT * i);
    auto [vx, vy, omega] = controller.Calculate(robotPose, state);
    static_cast<void>(vy);

    robotPose = robotPose + wpi::math::Twist2d{vx * DT, 0_m, omega * DT}.Exp();
  }

  auto& endPose = trajectory.Samples().back().pose;
  CHECK_NEAR_UNITS(endPose.X(), robotPose.X(), TOLERANCE);
  CHECK_NEAR_UNITS(endPose.Y(), robotPose.Y(), TOLERANCE);
  CHECK_NEAR_UNITS(wpi::math::AngleModulus(endPose.Rotation().Radians() -
                                           robotPose.Rotation().Radians()),
                   0_rad, ANGULAR_TOLERANCE);
}

TEST_CASE("LTVUnicycleControllerTest NoTurnFromLateralErrorAtStandstill",
          "[wpimath]") {
  constexpr wpi::units::second_t DT = 20_ms;

  wpi::math::LTVUnicycleController controller{
      {0.0625, 0.125, 2.5}, {4.0, 4.0}, DT};

  // Lateral error can't be corrected while stopped, so the controller
  // shouldn't turn in place in response to it
  for (auto velocity : {-1e-6_mps, 0_mps, 1e-6_mps}) {
    auto [vx, vy, omega] = controller.Calculate(
        wpi::math::Pose2d{0_m, 0_m, 0_rad},
        wpi::math::Pose2d{0_m, 0.1_m, 0_rad}, velocity, 0_rad_per_s);

    CHECK_NEAR_UNITS(vx, velocity, 1e-3_mps);
    CHECK(vy == 0_mps);
    CHECK_NEAR_UNITS(omega, 0_rad_per_s, 1e-3_rad_per_s);
  }
}
