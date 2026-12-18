// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/system/RobotController.hpp"

#include <functional>
#include <string>

#include "wpi/hal/CAN.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/Power.h"
#include "wpi/system/Errors.hpp"
#include "wpi/util/string.hpp"

using namespace wpi;

std::function<int64_t()> RobotController::m_timeSource = [] {
  return RobotController::GetMonotonicTime();
};

std::string RobotController::GetSerialNumber() {
  WPI_String serialNum;
  HAL_GetSerialNumber(&serialNum);
  std::string ret{wpi::util::to_string_view(&serialNum)};
  WPI_FreeString(&serialNum);
  return ret;
}

int32_t RobotController::GetTeamNumber() {
  return HAL_GetTeamNumber();
}

void RobotController::SetTimeSource(std::function<int64_t()> supplier) {
  m_timeSource = supplier;
}

int64_t RobotController::GetTime() {
  return m_timeSource();
}

int64_t RobotController::GetMonotonicTime() {
  return HAL_GetMonotonicTime();
}

wpi::units::volt_t RobotController::GetBatteryVoltage() {
  int32_t status = 0;
  double retVal = HAL_GetVinVoltage(&status);
  WPILIB_CheckErrorStatus(status, "GetBatteryVoltage");
  return wpi::units::volt_t{retVal};
}

bool RobotController::IsSysActive() {
  int32_t status = 0;
  bool retVal = HAL_GetSystemActive(&status);
  WPILIB_CheckErrorStatus(status, "IsSysActive");
  return retVal;
}

bool RobotController::IsBrownedOut() {
  int32_t status = 0;
  bool retVal = HAL_GetBrownedOut(&status);
  WPILIB_CheckErrorStatus(status, "IsBrownedOut");
  return retVal;
}

int RobotController::GetBrownoutCount() {
  int32_t status = 0;
  int retVal = HAL_GetBrownoutCount(&status);
  WPILIB_CheckErrorStatus(status, "GetBrownoutCount");
  return retVal;
}

int RobotController::GetCommsDisableCount() {
  int32_t status = 0;
  int retVal = HAL_GetCommsDisableCount(&status);
  WPILIB_CheckErrorStatus(status, "GetCommsDisableCount");
  return retVal;
}

bool RobotController::IsSystemTimeValid() {
  int32_t status = 0;
  bool retVal = HAL_GetSystemTimeValid(&status);
  WPILIB_CheckErrorStatus(status, "IsSystemTimeValid");
  return retVal;
}

double RobotController::GetCurrent3V3() {
  int32_t status = 0;
  double retVal = HAL_GetUserCurrent3V3(&status);
  WPILIB_CheckErrorStatus(status, "GetCurrent3V3");
  return retVal;
}

bool RobotController::GetEnabled3V3() {
  int32_t status = 0;
  bool retVal = HAL_GetUserActive3V3(&status);
  WPILIB_CheckErrorStatus(status, "GetEnabled3V3");
  return retVal;
}

int RobotController::GetFaultCount3V3() {
  int32_t status = 0;
  int retVal = HAL_GetUserCurrentFaults3V3(&status);
  WPILIB_CheckErrorStatus(status, "GetFaultCount3V3");
  return retVal;
}

void RobotController::SetBrownoutVoltages(wpi::units::volt_t brownoutVoltage,
                                          wpi::units::volt_t recoveryVoltage) {
  int32_t status = 0;
  HAL_SetBrownoutVoltages(brownoutVoltage.value(), recoveryVoltage.value(),
                          &status);
  WPILIB_CheckErrorStatus(status, "SetBrownoutVoltages");
}

wpi::units::celsius_t RobotController::GetCPUTemp() {
  int32_t status = 0;
  double retVal = HAL_GetCPUTemp(&status);
  WPILIB_CheckErrorStatus(status, "GetCPUTemp");
  return wpi::units::celsius_t{retVal};
}

double RobotController::GetCPUUtilization() {
  int32_t status = 0;
  double retVal = HAL_GetCPUUtilization(&status);
  WPILIB_CheckErrorStatus(status, "GetCPUUtilization");
  return retVal;
}

int64_t RobotController::GetRAMAvailable() {
  int32_t status = 0;
  int64_t retVal = HAL_GetRAMAvailable(&status);
  WPILIB_CheckErrorStatus(status, "GetRAMAvailable");
  return retVal;
}

int64_t RobotController::GetStorageAvailable() {
  int32_t status = 0;
  int64_t retVal = HAL_GetStorageAvailable(&status);
  WPILIB_CheckErrorStatus(status, "GetStorageAvailable");
  return retVal;
}

CANStatus RobotController::GetCANStatus(CANPort busId) {
  int32_t status = 0;
  float percentBusUtilization = 0;
  uint32_t busOffCount = 0;
  uint32_t txFullCount = 0;
  uint32_t receiveErrorCount = 0;
  uint32_t transmitErrorCount = 0;
  HAL_CAN_GetCANStatus(static_cast<int>(busId), &percentBusUtilization,
                       &busOffCount, &txFullCount, &receiveErrorCount,
                       &transmitErrorCount, &status);
  WPILIB_CheckErrorStatus(status, "GetCANStatus");
  return {percentBusUtilization, static_cast<int>(busOffCount),
          static_cast<int>(txFullCount), static_cast<int>(receiveErrorCount),
          static_cast<int>(transmitErrorCount)};
}

static_assert(static_cast<int>(CANBusMode::UNKNOWN) ==
              HAL_CAN_BUS_MODE_UNKNOWN);
static_assert(static_cast<int>(CANBusMode::CLASSIC) ==
              HAL_CAN_BUS_MODE_CLASSIC);
static_assert(static_cast<int>(CANBusMode::FD_5M) == HAL_CAN_BUS_MODE_FD_5M);
static_assert(static_cast<int>(CANBusMode::OTHER) == HAL_CAN_BUS_MODE_OTHER);

void RobotController::SetCANBusMode(CANPort busId, CANBusMode mode) {
  int32_t status = 0;
  HAL_CAN_SetBusMode(static_cast<int>(busId), static_cast<HAL_CANBusMode>(mode),
                     &status);
  WPILIB_CheckErrorStatus(status, "SetCANBusMode");
}

CANBusMode RobotController::GetCANBusMode(CANPort busId) {
  int32_t status = 0;
  auto mode = HAL_CAN_GetBusMode(static_cast<int>(busId), &status);
  WPILIB_CheckErrorStatus(status, "GetCANBusMode");
  return static_cast<CANBusMode>(mode);
}
