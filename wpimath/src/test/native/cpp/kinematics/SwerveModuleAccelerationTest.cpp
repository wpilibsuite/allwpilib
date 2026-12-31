// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/kinematics/SwerveModuleAcceleration.hpp"

#include <catch2/catch_test_macros.hpp>

#include "wpi/math/TestAssertions.hpp"
#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/angle.hpp"

using namespace wpi::math;

static constexpr double EPSILON = 1E-9;

TEST_CASE("SwerveModuleAccelerationTest DefaultConstructor", "[wpimath]") {
  SwerveModuleAcceleration moduleAcceleration;

  CHECK_NEAR(moduleAcceleration.acceleration.value(), 0.0, EPSILON);
  CHECK_NEAR(moduleAcceleration.angle.Radians().value(), 0.0, EPSILON);
}

TEST_CASE("SwerveModuleAccelerationTest ParameterizedConstructor",
          "[wpimath]") {
  SwerveModuleAcceleration moduleAcceleration{2.5_mps_sq, Rotation2d{1.5_rad}};

  CHECK_NEAR(moduleAcceleration.acceleration.value(), 2.5, EPSILON);
  CHECK_NEAR(moduleAcceleration.angle.Radians().value(), 1.5, EPSILON);
}

TEST_CASE("SwerveModuleAccelerationTest Equals", "[wpimath]") {
  SwerveModuleAcceleration moduleAcceleration1{2.0_mps_sq, Rotation2d{1.5_rad}};
  SwerveModuleAcceleration moduleAcceleration2{2.0_mps_sq, Rotation2d{1.5_rad}};
  SwerveModuleAcceleration moduleAcceleration3{2.1_mps_sq, Rotation2d{1.5_rad}};

  CHECK(moduleAcceleration1 == moduleAcceleration2);
  CHECK(moduleAcceleration1 != moduleAcceleration3);
}
