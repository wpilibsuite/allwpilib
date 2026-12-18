// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/rotation/QuadratureEncoder.hpp"

#include <format>

#include "wpi/hal/QuadratureEncoder.h"
#include "wpi/system/Errors.hpp"
#include "wpi/telemetry/TelemetryTable.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi;

QuadratureEncoder::QuadratureEncoder(int aChannel, int bChannel,
                                     bool reverseDirection,
                                     EncodingType encodingType) {
  InitQuadratureEncoder(aChannel, bChannel, reverseDirection, encodingType);
}

int QuadratureEncoder::Get() const {
  int32_t status = 0;
  int value = HAL_GetQuadratureEncoder(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "Get");
  return value;
}

void QuadratureEncoder::Reset() {
  int32_t status = 0;
  HAL_ResetQuadratureEncoder(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "Reset");
}

bool QuadratureEncoder::GetStopped() const {
  int32_t status = 0;
  bool value = HAL_GetQuadratureEncoderStopped(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetStopped");
  return value;
}

bool QuadratureEncoder::GetDirection() const {
  int32_t status = 0;
  bool value = HAL_GetQuadratureEncoderDirection(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetDirection");
  return value;
}

int QuadratureEncoder::GetRaw() const {
  int32_t status = 0;
  int value = HAL_GetQuadratureEncoderRaw(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetRaw");
  return value;
}

int QuadratureEncoder::GetEncodingScale() const {
  int32_t status = 0;
  int val = HAL_GetQuadratureEncoderEncodingScale(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetEncodingScale");
  return val;
}

double QuadratureEncoder::GetDistance() const {
  int32_t status = 0;
  double value = HAL_GetQuadratureEncoderDistance(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetDistance");
  return value;
}

double QuadratureEncoder::GetRate() const {
  int32_t status = 0;
  double value = HAL_GetQuadratureEncoderRate(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetRate");
  return value;
}

void QuadratureEncoder::SetRateWindow(wpi::units::millisecond_t window) {
  int32_t status = 0;
  HAL_SetQuadratureEncoderRateWindow(
      m_encoder, static_cast<int32_t>(window.value()), &status);
  WPILIB_CheckErrorStatus(status, "SetRateWindow");
}

void QuadratureEncoder::SetDistancePerPulse(double distancePerPulse) {
  int32_t status = 0;
  HAL_SetQuadratureEncoderDistancePerPulse(m_encoder, distancePerPulse,
                                           &status);
  WPILIB_CheckErrorStatus(status, "SetDistancePerPulse");
}

double QuadratureEncoder::GetDistancePerPulse() const {
  int32_t status = 0;
  double distancePerPulse =
      HAL_GetQuadratureEncoderDistancePerPulse(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetDistancePerPulse");
  return distancePerPulse;
}

void QuadratureEncoder::SetReverseDirection(bool reverseDirection) {
  int32_t status = 0;
  HAL_SetQuadratureEncoderReverseDirection(m_encoder, reverseDirection,
                                           &status);
  WPILIB_CheckErrorStatus(status, "SetReverseDirection");
}

void QuadratureEncoder::SetSimDevice(HAL_SimDeviceHandle device) {
  HAL_SetQuadratureEncoderSimDevice(m_encoder, device);
}

int QuadratureEncoder::GetFPGAIndex() const {
  int32_t status = 0;
  int val = HAL_GetQuadratureEncoderFPGAIndex(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "GetFPGAIndex");
  return val;
}

void QuadratureEncoder::LogTo(wpi::telemetry::TelemetryTable& table) const {
  table.Log("Velocity", GetRate());
  table.Log("Distance", GetDistance());
  table.Log("Distance per Tick", GetDistancePerPulse());
}

std::string_view QuadratureEncoder::GetTelemetryType() const {
  return "QuadratureEncoder";
}

void QuadratureEncoder::InitQuadratureEncoder(int aChannel, int bChannel,
                                              bool reverseDirection,
                                              EncodingType encodingType) {
  int32_t status = 0;
  m_encoder = HAL_InitializeQuadratureEncoder(
      aChannel, bChannel, reverseDirection,
      static_cast<HAL_QuadratureEncoderEncodingType>(encodingType), &status);
  WPILIB_CheckErrorStatus(status, "InitQuadratureEncoder");

  const char* type = [&] {
    switch (encodingType) {
      case EncodingType::X1:
        return "QuadratureEncoder:1x";
      case EncodingType::X2:
        return "QuadratureEncoder:2x";
      case EncodingType::X4:
        return "QuadratureEncoder:4x";
    }
    return "QuadratureEncoder";
  }();
  wpi::util::ReportUsage(std::format("IO[{},{}]", aChannel, bChannel), type);
}

double QuadratureEncoder::DecodingScaleFactor() const {
  int32_t status = 0;
  double val = HAL_GetQuadratureEncoderDecodingScaleFactor(m_encoder, &status);
  WPILIB_CheckErrorStatus(status, "DecodingScaleFactor");
  return val;
}
