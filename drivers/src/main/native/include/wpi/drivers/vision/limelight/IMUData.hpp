// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/math/geometry/Quaternion.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_velocity.hpp"

namespace wpi::limelight {

/**
 * The state of the camera's internal IMU.
 */
struct IMUData {
  /** Orientation quaternion */
  wpi::math::Quaternion quaternion;
  /** Final fused robot yaw in degrees. MegaTag2 uses this value. Includes
   *  yawOffset */
  wpi::units::degree_t robotYaw{0.0};
  /** Yaw offset in degrees currently applied to the internal IMU */
  wpi::units::degree_t yawOffset{0.0};
  /** Internal IMU roll in degrees */
  wpi::units::degree_t roll{0.0};
  /** Internal IMU pitch in degrees */
  wpi::units::degree_t pitch{0.0};
  /** Raw internal IMU yaw in degrees, before yawOffset. See
   *  robotYaw */
  wpi::units::degree_t yaw{0.0};
  /** Gyro angular velocity about X in degrees per second */
  wpi::units::degrees_per_second_t gyroX{0.0};
  /** Gyro angular velocity about Y in degrees per second */
  wpi::units::degrees_per_second_t gyroY{0.0};
  /** Gyro angular velocity about Z in degrees per second */
  wpi::units::degrees_per_second_t gyroZ{0.0};
  /** Accelerometer X (forward) axis */
  wpi::units::meters_per_second_squared_t accelX{0.0};
  /** Accelerometer Y (left) axis */
  wpi::units::meters_per_second_squared_t accelY{0.0};
  /** Accelerometer Z (up) axis */
  wpi::units::meters_per_second_squared_t accelZ{0.0};
};

}  // namespace wpi::limelight
