// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/simulation/SystemcoreSim.hpp"

#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "callback_helpers/TestCallbackHelpers.hpp"
#include "wpi/hal/CAN.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/Power.h"
#include "wpi/system/RobotController.hpp"

namespace wpi::sim {

TEST_CASE("SystemcoreSimTest SetVin", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  DoubleCallback voltageCallback;
  auto voltageCb = SystemcoreSim::RegisterVInVoltageCallback(
      voltageCallback.GetCallback(), false);
  constexpr double TEST_VOLTAGE = 1.91;

  SystemcoreSim::SetVInVoltage(wpi::units::volt_t{TEST_VOLTAGE});
  CHECK(voltageCallback.WasTriggered());
  CHECK(TEST_VOLTAGE == voltageCallback.GetLastValue());
  CHECK(TEST_VOLTAGE == SystemcoreSim::GetVInVoltage().value());
  CHECK(TEST_VOLTAGE == RobotController::GetBatteryVoltage().value());
}

TEST_CASE("SystemcoreSimTest SetBrownout", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  DoubleCallback brownoutVoltageCallback;
  DoubleCallback recoveryVoltageCallback;
  auto brownoutVoltageCb = SystemcoreSim::RegisterBrownoutVoltageCallback(
      brownoutVoltageCallback.GetCallback(), false);
  auto recoveryVoltageCb =
      SystemcoreSim::RegisterBrownoutRecoveryVoltageCallback(
          recoveryVoltageCallback.GetCallback(), false);
  double recoveryVoltageDuringBrownoutCallback = 0.0;
  double brownoutVoltageDuringRecoveryCallback = 0.0;
  auto brownoutConsistencyCb = SystemcoreSim::RegisterBrownoutVoltageCallback(
      [&](std::string_view, const HAL_Value*) {
        recoveryVoltageDuringBrownoutCallback =
            SystemcoreSim::GetBrownoutRecoveryVoltage().value();
      },
      false);
  auto recoveryConsistencyCb =
      SystemcoreSim::RegisterBrownoutRecoveryVoltageCallback(
          [&](std::string_view, const HAL_Value*) {
            brownoutVoltageDuringRecoveryCallback =
                SystemcoreSim::GetBrownoutVoltage().value();
          },
          false);
  constexpr double REQUESTED_BROWNOUT_VOLTAGE = 7.5004;
  constexpr double REQUESTED_RECOVERY_VOLTAGE = 8.0003;
  constexpr double EXPECTED_BROWNOUT_VOLTAGE = 7.5;
  constexpr double EXPECTED_RECOVERY_VOLTAGE = 8.0;

  RobotController::SetBrownoutVoltages(
      wpi::units::volt_t{REQUESTED_BROWNOUT_VOLTAGE},
      wpi::units::volt_t{REQUESTED_RECOVERY_VOLTAGE});
  CHECK(brownoutVoltageCallback.WasTriggered());
  CHECK(recoveryVoltageCallback.WasTriggered());
  CHECK(EXPECTED_BROWNOUT_VOLTAGE == brownoutVoltageCallback.GetLastValue());
  CHECK(EXPECTED_RECOVERY_VOLTAGE == recoveryVoltageCallback.GetLastValue());
  CHECK(EXPECTED_RECOVERY_VOLTAGE == recoveryVoltageDuringBrownoutCallback);
  CHECK(EXPECTED_BROWNOUT_VOLTAGE == brownoutVoltageDuringRecoveryCallback);
  CHECK(EXPECTED_BROWNOUT_VOLTAGE ==
        SystemcoreSim::GetBrownoutVoltage().value());
  CHECK(EXPECTED_RECOVERY_VOLTAGE ==
        SystemcoreSim::GetBrownoutRecoveryVoltage().value());
}

TEST_CASE("SystemcoreSimTest Rejects invalid brownout thresholds",
          "[wpilibc][simulation]") {
  constexpr double DEFAULT_BROWNOUT_VOLTAGE = 6.75;
  constexpr double DEFAULT_RECOVERY_VOLTAGE = 7.25;

  auto checkInvalidPair = [](double brownoutVoltage, double recoveryVoltage) {
    SystemcoreSim::ResetData();
    int32_t status = 0;

    HAL_SetBrownoutVoltages(brownoutVoltage, recoveryVoltage, &status);

    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
    CHECK(SystemcoreSim::GetBrownoutVoltage().value() ==
          DEFAULT_BROWNOUT_VOLTAGE);
    CHECK(SystemcoreSim::GetBrownoutRecoveryVoltage().value() ==
          DEFAULT_RECOVERY_VOLTAGE);
  };

  checkInvalidPair(4.99, 7.0);
  checkInvalidPair(6.5, 8.51);
  checkInvalidPair(6.5, 6.99);
}

TEST_CASE("SystemcoreSimTest CAN bus mode", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  EnumCallback modeCallback;
  auto modeCb = SystemcoreSim::RegisterCANBusModeCallback(
      CANPort::CAN_S1, modeCallback.GetCallback(), false);
  CHECK(RobotController::GetCANBusMode(CANPort::CAN_S1) == CANBusMode::CLASSIC);

  RobotController::SetCANBusMode(CANPort::CAN_S1, CANBusMode::FD_5M);
  CHECK(modeCallback.WasTriggered());
  CHECK(modeCallback.GetLastValue() == HAL_CAN_BUS_MODE_FD_5M);
  CHECK(SystemcoreSim::GetCANBusMode(CANPort::CAN_S1) == CANBusMode::FD_5M);
  CHECK(RobotController::GetCANBusMode(CANPort::CAN_S1) == CANBusMode::FD_5M);
  CHECK(RobotController::GetCANBusMode(CANPort::CAN_S0) == CANBusMode::CLASSIC);

  SystemcoreSim::SetCANBusMode(CANPort::CAN_S1, CANBusMode::OTHER);
  CHECK(RobotController::GetCANBusMode(CANPort::CAN_S1) == CANBusMode::OTHER);
}

TEST_CASE("SystemcoreSimTest Rejects invalid CAN bus modes",
          "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  auto checkRejected = [](int32_t busId, HAL_CANBusMode mode,
                          int32_t expected) {
    int32_t status = 0;
    HAL_CAN_SetBusMode(busId, mode, &status);
    HAL_GetLastError(&status);
    CHECK(status == expected);
  };

  checkRejected(1, HAL_CAN_BUS_MODE_OTHER, HAL_PARAMETER_OUT_OF_RANGE);
  checkRejected(1, HAL_CAN_BUS_MODE_UNKNOWN, HAL_PARAMETER_OUT_OF_RANGE);
  checkRejected(5, HAL_CAN_BUS_MODE_FD_5M, HAL_RESOURCE_OUT_OF_RANGE);

  int32_t status = 0;
  CHECK(HAL_CAN_GetBusMode(5, &status) == HAL_CAN_BUS_MODE_UNKNOWN);
  HAL_GetLastError(&status);
  CHECK(status == HAL_RESOURCE_OUT_OF_RANGE);

  CHECK(SystemcoreSim::GetCANBusMode(CANPort::CAN_D0) == CANBusMode::UNKNOWN);
  CHECK(RobotController::GetCANBusMode(CANPort::CAN_S1) == CANBusMode::CLASSIC);
}

TEST_CASE("SystemcoreSimTest Set3V3", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  DoubleCallback currentCallback;
  BooleanCallback activeCallback;
  IntCallback faultCallback;
  auto currentCb = SystemcoreSim::RegisterUserCurrent3V3Callback(
      currentCallback.GetCallback(), false);
  auto activeCb = SystemcoreSim::RegisterUserActive3V3Callback(
      activeCallback.GetCallback(), false);
  auto faultsCb = SystemcoreSim::RegisterUserFaults3V3Callback(
      faultCallback.GetCallback(), false);
  constexpr double TEST_CURRENT = 174;
  constexpr int TEST_FAULTS = 229;

  SystemcoreSim::SetUserCurrent3V3(wpi::units::ampere_t{TEST_CURRENT});
  CHECK(currentCallback.WasTriggered());
  CHECK(TEST_CURRENT == currentCallback.GetLastValue());
  CHECK(TEST_CURRENT == SystemcoreSim::GetUserCurrent3V3().value());
  CHECK(TEST_CURRENT == RobotController::GetCurrent3V3());

  SystemcoreSim::SetUserActive3V3(false);
  CHECK(activeCallback.WasTriggered());
  CHECK_FALSE(activeCallback.GetLastValue());
  CHECK_FALSE(SystemcoreSim::GetUserActive3V3());
  CHECK_FALSE(RobotController::GetEnabled3V3());

  SystemcoreSim::SetUserFaults3V3(TEST_FAULTS);
  CHECK(faultCallback.WasTriggered());
  CHECK(TEST_FAULTS == faultCallback.GetLastValue());
  CHECK(TEST_FAULTS == SystemcoreSim::GetUserFaults3V3());
  CHECK(TEST_FAULTS == RobotController::GetFaultCount3V3());
}

TEST_CASE("SystemcoreSimTest SetCPUTemp", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  DoubleCallback callback;
  auto cbHandle =
      SystemcoreSim::RegisterCPUTempCallback(callback.GetCallback(), false);
  constexpr double CPU_TEMP = 100.0;

  SystemcoreSim::SetCPUTemp(wpi::units::celsius_t{CPU_TEMP});
  CHECK(callback.WasTriggered());
  CHECK(CPU_TEMP == callback.GetLastValue());
  CHECK(CPU_TEMP == SystemcoreSim::GetCPUTemp().value());
  CHECK(CPU_TEMP == RobotController::GetCPUTemp().value());
}

TEST_CASE("SystemcoreSimTest SetCPUUtilization", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  DoubleCallback callback;
  auto cbHandle = SystemcoreSim::RegisterCPUUtilizationCallback(
      callback.GetCallback(), false);
  constexpr double CPU_UTILIZATION = 42.5;

  SystemcoreSim::SetCPUUtilization(CPU_UTILIZATION);
  CHECK(callback.WasTriggered());
  CHECK(CPU_UTILIZATION == callback.GetLastValue());
  CHECK(CPU_UTILIZATION == SystemcoreSim::GetCPUUtilization());
  CHECK(CPU_UTILIZATION == RobotController::GetCPUUtilization());
}

TEST_CASE("SystemcoreSimTest SetRAMAvailable", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  LongCallback callback;
  auto cbHandle = SystemcoreSim::RegisterRAMAvailableCallback(
      callback.GetCallback(), false);
  // Larger than 32 bits, like the free RAM on a real Systemcore.
  constexpr int64_t RAM_AVAILABLE = 3692871680;

  SystemcoreSim::SetRAMAvailable(RAM_AVAILABLE);
  CHECK(callback.WasTriggered());
  CHECK(RAM_AVAILABLE == callback.GetLastValue());
  CHECK(RAM_AVAILABLE == SystemcoreSim::GetRAMAvailable());
  CHECK(RAM_AVAILABLE == RobotController::GetRAMAvailable());
}

TEST_CASE("SystemcoreSimTest SetStorageAvailable", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  LongCallback callback;
  auto cbHandle = SystemcoreSim::RegisterStorageAvailableCallback(
      callback.GetCallback(), false);
  constexpr int64_t STORAGE_AVAILABLE = 4975919104;

  SystemcoreSim::SetStorageAvailable(STORAGE_AVAILABLE);
  CHECK(callback.WasTriggered());
  CHECK(STORAGE_AVAILABLE == callback.GetLastValue());
  CHECK(STORAGE_AVAILABLE == SystemcoreSim::GetStorageAvailable());
  CHECK(STORAGE_AVAILABLE == RobotController::GetStorageAvailable());
}

TEST_CASE("SystemcoreSimTest SetBrownoutCount", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  IntCallback callback;
  auto cbHandle = SystemcoreSim::RegisterBrownoutCountCallback(
      callback.GetCallback(), false);
  constexpr int BROWNOUT_COUNT = 3;

  SystemcoreSim::SetBrownoutCount(BROWNOUT_COUNT);
  CHECK(callback.WasTriggered());
  CHECK(BROWNOUT_COUNT == callback.GetLastValue());
  CHECK(BROWNOUT_COUNT == SystemcoreSim::GetBrownoutCount());
  CHECK(BROWNOUT_COUNT == RobotController::GetBrownoutCount());
}

TEST_CASE("SystemcoreSimTest SetTeamNumber", "[wpilibc][simulation]") {
  SystemcoreSim::ResetData();

  IntCallback callback;
  auto cbHandle =
      SystemcoreSim::RegisterTeamNumberCallback(callback.GetCallback(), false);
  constexpr int TEAM_NUMBER = 9999;

  SystemcoreSim::SetTeamNumber(TEAM_NUMBER);
  CHECK(callback.WasTriggered());
  CHECK(TEAM_NUMBER == callback.GetLastValue());
  CHECK(TEAM_NUMBER == SystemcoreSim::GetTeamNumber());
  CHECK(TEAM_NUMBER == RobotController::GetTeamNumber());
}

TEST_CASE("SystemcoreSimTest SetSerialNumber", "[wpilibc][simulation]") {
  const std::string SERIAL_NUM = "Hello";

  SystemcoreSim::ResetData();

  SystemcoreSim::SetSerialNumber(SERIAL_NUM);
  CHECK(SERIAL_NUM == SystemcoreSim::GetSerialNumber());
  CHECK(SERIAL_NUM == RobotController::GetSerialNumber());

  const std::string SERIAL_NUMBER_OVERFLOW = "SerialNumberIsTooLong";
  const std::string SERIAL_NUMBER_TRUNCATED =
      SERIAL_NUMBER_OVERFLOW.substr(0, 16);

  SystemcoreSim::SetSerialNumber(SERIAL_NUMBER_OVERFLOW);
  CHECK(SERIAL_NUMBER_TRUNCATED == SystemcoreSim::GetSerialNumber());
  CHECK(SERIAL_NUMBER_TRUNCATED == RobotController::GetSerialNumber());
}

}  // namespace wpi::sim
