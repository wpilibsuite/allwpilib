// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <functional>
#include <string>

#include "wpi/hardware/bus/CANBusMode.hpp"
#include "wpi/hardware/bus/CANPort.hpp"
#include "wpi/units/temperature.hpp"
#include "wpi/units/voltage.hpp"

namespace wpi {

struct CANStatus {
  float percentBusUtilization;
  int busOffCount;
  int txFullCount;
  int receiveErrorCount;
  int transmitErrorCount;
};

class RobotController {
 public:
  RobotController() = delete;

  /**
   * Return the serial number of the Systemcore.
   *
   * @return The serial number of the Systemcore.
   */
  static std::string GetSerialNumber();

  /**
   * Returns the team number configured for the robot controller.
   *
   * @return team number, or 0 if not found.
   */
  static int32_t GetTeamNumber();

  /**
   * Sets a new source to provide the clock time in nanoseconds. Changing this
   * affects the return value of {@code GetTime}.
   *
   * @param supplier Function to return the time in nanoseconds.
   */
  static void SetTimeSource(std::function<int64_t()> supplier);

  /**
   * Read the nanosecond timestamp. By default, the time is based on the
   * monotonic clock. However, the return value of this method may be modified
   * to use any time base, including non-monotonic and non-continuous time
   * bases.
   *
   * @return The current time in nanoseconds.
   */
  static int64_t GetTime();

  /**
   * Read the nanosecond-resolution monotonic timer.
   *
   * @return The current monotonic time in nanoseconds.
   */
  static int64_t GetMonotonicTime();

  /**
   * Read the battery voltage.
   *
   * @return The battery voltage in Volts.
   */
  static wpi::units::volt_t GetBatteryVoltage();

  /**
   * Check if the outputs are enabled.
   *
   * The outputs may be disabled if the robot is disabled or e-stopped, the
   * watchdog has expired, or if the Systemcore browns out.
   *
   * @return True if the outputs are enabled.
   */
  static bool IsSysActive();

  /**
   * Check if the system is browned out.
   *
   * @return True if the system is browned out
   */
  static bool IsBrownedOut();

  /**
   * Gets the number of times the system has entered a brownout.
   *
   * @return the number of brownouts
   */
  static int GetBrownoutCount();

  /**
   * Gets the number of times the system has been disabled due to communication
   * errors with the Driver Station.
   *
   * @return number of disables due to communication errors.
   */
  static int GetCommsDisableCount();

  /**
   * Gets if the system time is valid.
   *
   * @return True if the system time is valid, false otherwise
   */
  static bool IsSystemTimeValid();

  /**
   * Get the current output of the 3.3V rail.
   *
   * @return The controller 3.3V rail output current value in Amps
   */
  static double GetCurrent3V3();

  /**
   * Get the enabled state of the 3.3V rail. The rail may be disabled due to a
   * controller brownout, a short circuit on the rail, or controller
   * over-voltage.
   *
   * @return The controller 3.3V rail enabled value. True for enabled.
   */
  static bool GetEnabled3V3();

  /**
   * Get the count of the total current faults on the 3.3V rail, as counted by
   * the system server. This can include faults from before the robot program
   * started.
   *
   * @return The number of faults
   */
  static int GetFaultCount3V3();

  /**
   * Set the voltages where the robot will enter and recover from brownout.
   *
   * The brownout voltage must be between 5 V and 8 V, inclusive. The recovery
   * voltage must be no greater than 8.5 V and at least 0.5 V above the brownout
   * voltage.
   *
   * @param brownoutVoltage the voltage where the robot will enter brownout
   * @param recoveryVoltage the voltage where the robot will recover from
   *                        brownout
   */
  static void SetBrownoutVoltages(wpi::units::volt_t brownoutVoltage,
                                  wpi::units::volt_t recoveryVoltage);

  /**
   * Get the current CPU temperature.
   *
   * @return current CPU temperature
   */
  static wpi::units::celsius_t GetCPUTemp();

  /**
   * Get the current CPU utilization.
   *
   * @return current CPU utilization as a percentage (0-100)
   */
  static double GetCPUUtilization();

  /**
   * Get the amount of RAM currently available.
   *
   * @return available RAM in bytes
   */
  static int64_t GetRAMAvailable();

  /**
   * Get the amount of storage currently available.
   *
   * @return available storage in bytes
   */
  static int64_t GetStorageAvailable();

  /**
   * Get the current status of the CAN bus.
   *
   * @param busId The bus ID.
   * @return The status of the CAN bus
   */
  static CANStatus GetCANStatus(CANPort busId);

  /**
   * Set the mode of a Systemcore CAN bus and wait for the bus to come back up.
   *
   * Call this at startup, before using devices on the bus. Buses start on
   * classic CAN every boot. Reports an error if the bus is owned by a device
   * or a vendor library.
   *
   * @param busId The bus ID (CAN_S0 to CAN_S4).
   * @param mode CANBusMode::CLASSIC or CANBusMode::FD_5M
   */
  static void SetCANBusMode(CANPort busId, CANBusMode mode);

  /**
   * Get the mode of a Systemcore CAN bus.
   *
   * @param busId The bus ID (CAN_S0 to CAN_S4).
   * @return The mode of the CAN bus
   */
  static CANBusMode GetCANBusMode(CANPort busId);

 private:
  static std::function<int64_t()> m_timeSource;
};

}  // namespace wpi
