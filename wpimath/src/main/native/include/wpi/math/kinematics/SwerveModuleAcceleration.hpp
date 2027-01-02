// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/math.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::math {
/**
 * Represents the acceleration of one swerve module.
 */
struct WPILIB_DLLEXPORT SwerveModuleAcceleration {
  /**
   * Acceleration of the wheel of the module.
   */
  units::meters_per_second_squared_t acceleration = 0_mps_sq;

  /**
   * Angle of the module.
   */
  Rotation2d angle;

  /**
   * Checks equality between this SwerveModuleAcceleration and another object.
   *
   * @param other The other object.
   * @return Whether the two objects are equal.
   */
  constexpr bool operator==(const SwerveModuleAcceleration& other) const {
    return units::math::abs(acceleration - other.acceleration) < 1E-9_mps_sq &&
           angle == other.angle;
  }
};
}  // namespace wpi::math

#include "wpi/math/kinematics/proto/SwerveModuleAccelerationProto.hpp"
#include "wpi/math/kinematics/struct/SwerveModuleAccelerationStruct.hpp"
