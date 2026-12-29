// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/imu/OnboardIMU.hpp"

#include "wpi/hal/IMU.h"
#include "wpi/system/Errors.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi;

OnboardIMU::OnboardIMU(MountOrientation mountOrientation)
    : m_mountOrientation{mountOrientation} {
  wpi::util::ReportUsage("OnboardIMU", "");
}

wpi::units::radian_t OnboardIMU::GetYawNoOffset() const {
  int64_t timestamp;
  double val;
  switch (m_mountOrientation) {
    case FLAT:
      val = HAL_GetIMUYawFlat(&timestamp);
      break;
    case LANDSCAPE:
      val = HAL_GetIMUYawLandscape(&timestamp);
      break;
    case PORTRAIT:
      val = HAL_GetIMUYawPortrait(&timestamp);
      break;
    default:
      val = 0;
  }
  return wpi::units::radian_t{val};
}

wpi::units::radian_t OnboardIMU::GetYaw() const {
  return GetYawNoOffset() - m_yawOffset;
}

void OnboardIMU::ResetYaw() {
  m_yawOffset = GetYawNoOffset();
}

void OnboardIMU::SetYawTrim(wpi::units::radian_t yawTrim) {
  int32_t status = 0;
  HAL_SetIMUYawTrim(yawTrim.value(), &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
}

wpi::math::Rotation2d OnboardIMU::GetRotation2d() {
  return wpi::math::Rotation2d{GetYaw()};
}

wpi::math::Rotation3d OnboardIMU::GetRotation3d() {
  return wpi::math::Rotation3d{GetQuaternion()};
}

wpi::math::Quaternion OnboardIMU::GetQuaternion() {
  HAL_Quaternion val;
  int32_t status = 0;
  HAL_GetIMUQuaternion(&val, &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::math::Quaternion{val.w, val.x, val.y, val.z};
}

wpi::units::radian_t OnboardIMU::GetAngleX() {
  HAL_EulerAngles3d val;
  int32_t status = 0;
  switch (m_mountOrientation) {
    case FLAT:
      HAL_GetIMUEulerAnglesFlat(&val, &status);
      break;
    case LANDSCAPE:
      HAL_GetIMUEulerAnglesLandscape(&val, &status);
      break;
    case PORTRAIT:
      HAL_GetIMUEulerAnglesPortrait(&val, &status);
      break;
  }
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::radian_t{val.x};
}

wpi::units::radian_t OnboardIMU::GetAngleY() {
  HAL_EulerAngles3d val;
  int32_t status = 0;
  switch (m_mountOrientation) {
    case FLAT:
      HAL_GetIMUEulerAnglesFlat(&val, &status);
      break;
    case LANDSCAPE:
      HAL_GetIMUEulerAnglesLandscape(&val, &status);
      break;
    case PORTRAIT:
      HAL_GetIMUEulerAnglesPortrait(&val, &status);
      break;
  }
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::radian_t{val.y};
}

wpi::units::radian_t OnboardIMU::GetAngleZ() {
  HAL_EulerAngles3d val;
  int32_t status = 0;
  switch (m_mountOrientation) {
    case FLAT:
      HAL_GetIMUEulerAnglesFlat(&val, &status);
      break;
    case LANDSCAPE:
      HAL_GetIMUEulerAnglesLandscape(&val, &status);
      break;
    case PORTRAIT:
      HAL_GetIMUEulerAnglesPortrait(&val, &status);
      break;
  }
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::radian_t{val.z};
}

wpi::units::radians_per_second_t OnboardIMU::GetGyroRateX() {
  HAL_GyroRate3d val;
  int32_t status = 0;
  HAL_GetIMUGyroRates(&val, &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::radians_per_second_t{val.x};
}

wpi::units::radians_per_second_t OnboardIMU::GetGyroRateY() {
  HAL_GyroRate3d val;
  int32_t status = 0;
  HAL_GetIMUGyroRates(&val, &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::radians_per_second_t{val.y};
}

wpi::units::radians_per_second_t OnboardIMU::GetGyroRateZ() {
  HAL_GyroRate3d val;
  int32_t status = 0;
  HAL_GetIMUGyroRates(&val, &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::radians_per_second_t{val.z};
}

wpi::units::meters_per_second_squared_t OnboardIMU::GetAccelX() {
  HAL_Acceleration3d val;
  int32_t status = 0;
  HAL_GetIMUAcceleration(&val, &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::meters_per_second_squared_t{val.x};
}

wpi::units::meters_per_second_squared_t OnboardIMU::GetAccelY() {
  HAL_Acceleration3d val;
  int32_t status = 0;
  HAL_GetIMUAcceleration(&val, &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::meters_per_second_squared_t{val.y};
}

wpi::units::meters_per_second_squared_t OnboardIMU::GetAccelZ() {
  HAL_Acceleration3d val;
  int32_t status = 0;
  HAL_GetIMUAcceleration(&val, &status);
  WPILIB_CheckErrorStatus(status, "Onboard IMU");
  return wpi::units::meters_per_second_squared_t{val.z};
}

void OnboardIMU::LogTo(wpi::telemetry::TelemetryTable& table) const {
  // Log a plain double, as logging a unit type converts it to radians
  table.SetProperty("Value", "unit", "\"deg\"");
  table.Log("Value", wpi::units::degree_t{GetYaw()}.value());
}

std::string_view OnboardIMU::GetTelemetryType() const {
  return "Gyro";
}
