// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string_view>

#include "wpi/math/geometry/Quaternion.hpp"
#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/telemetry/TelemetryLoggable.hpp"
#include "wpi/telemetry/TelemetryTable.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_velocity.hpp"

namespace wpi {

/**
 * Onboard IMU for Systemcore, Romi, and XRP.
 *
 * For Romi and XRP, use FLAT. Sensor axes follow the firmware's convention,
 * with yaw taken from the continuous Z angle. The simulation extension
 * supplies the sensor data; no separate gyro object is required.
 * Acceleration includes gravity.
 */
class OnboardIMU : public wpi::telemetry::TelemetryLoggable {
 public:
  /**
   * A mount orientation of Systemcore
   */
  enum MountOrientation {
    /** Flat (mounted parallel to the ground). */
    FLAT,
    /** Landscape (vertically mounted with long edge of Systemcore parallel to
       the ground). */
    LANDSCAPE,
    /** Portrait (vertically mounted with the short edge of Systemcore parallel
       to the ground). */
    PORTRAIT
  };

  /**
   * Constructs a handle to the onboard IMU.
   * @param mountOrientation the mount orientation of Systemcore to determine
   * yaw; use FLAT for Romi and XRP.
   */
  explicit OnboardIMU(MountOrientation mountOrientation);

  /**
   * Get the yaw value
   * @return yaw value
   * @Common This is one of the commonly used methods for this class
   */
  wpi::units::radian_t GetYaw() const;

  /**
   * Reset the current yaw value to 0. Future reads of the yaw value will be
   * relative to the current orientation.
   *
   * @Common This is one of the commonly used methods for this class
   */
  void ResetYaw();

  /**
   * Set the yaw trim, in angle per revolution.
   *
   * @param yawTrim the yaw trim per revolution
   */
  void SetYawTrim(wpi::units::radian_t yawTrim);

  /**
   * Get the yaw as a wpi::math::Rotation2d.
   * @return yaw
   */
  wpi::math::Rotation2d GetRotation2d();

  /**
   * Get the 3D orientation as a wpi::math::Rotation3d.
   * @return 3D orientation
   */
  wpi::math::Rotation3d GetRotation3d();

  /**
   * Get the 3D orientation as a wpi::math::Quaternion.
   * @return 3D orientation
   */
  wpi::math::Quaternion GetQuaternion();

  /**
   * Get the angle about the X axis of the IMU.
   * @return angle about the X axis
   */
  wpi::units::radian_t GetAngleX();

  /**
   * Get the angle about the Y axis of the IMU.
   * @return angle about the Y axis
   */
  wpi::units::radian_t GetAngleY();

  /**
   * Get the angle about the Z axis of the IMU.
   * @return angle about the Z axis
   */
  wpi::units::radian_t GetAngleZ();

  /**
   * Get the angular rate about the X axis of the IMU.
   * @return angular rate about the X axis
   */
  wpi::units::radians_per_second_t GetGyroRateX();

  /**
   * Get the angular rate about the Y axis of the IMU.
   * @return angular rate about the Y axis
   */
  wpi::units::radians_per_second_t GetGyroRateY();

  /**
   * Get the angular rate about the Z axis of the IMU.
   * @return angular rate about the Z axis
   */
  wpi::units::radians_per_second_t GetGyroRateZ();

  /**
   * Get the acceleration along the X axis of the IMU.
   * @return acceleration along the X axis
   */
  wpi::units::meters_per_second_squared_t GetAccelX();

  /**
   * Get the acceleration along the Y axis of the IMU.
   * @return acceleration along the Y axis
   */
  wpi::units::meters_per_second_squared_t GetAccelY();

  /**
   * Get the acceleration along the Z axis of the IMU.
   * @return acceleration along the Z axis
   */
  wpi::units::meters_per_second_squared_t GetAccelZ();

  void LogTo(wpi::telemetry::TelemetryTable& table) const override;

  std::string_view GetTelemetryType() const override;

 private:
  wpi::units::radian_t GetYawNoOffset() const;
  MountOrientation m_mountOrientation;
  wpi::units::radian_t m_yawOffset{0};
};
}  // namespace wpi
