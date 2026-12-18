// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>
#include <string>

#include "wpi/hardware/bus/CANBusMode.hpp"
#include "wpi/hardware/bus/CANPort.hpp"
#include "wpi/simulation/CallbackStore.hpp"
#include "wpi/system/RobotController.hpp"
#include "wpi/units/current.hpp"
#include "wpi/units/temperature.hpp"
#include "wpi/units/voltage.hpp"

namespace wpi::sim {

/**
 * A utility class to control a simulated Systemcore.
 */
class SystemcoreSim {
 public:
  /**
   * Register a callback to be run whenever the Vin voltage changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterVInVoltageCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Measure the Vin voltage.
   *
   * @return the Vin voltage
   */
  static wpi::units::volt_t GetVInVoltage();

  /**
   * Define the Vin voltage.
   *
   * @param vInVoltage the new voltage
   */
  static void SetVInVoltage(wpi::units::volt_t vInVoltage);

  /**
   * Register a callback to be run whenever the 3.3V rail current changes.
   *
   * @param callback the callback
   * @param initialNotify whether the callback should be called with the
   *                      initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterUserCurrent3V3Callback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Measure the 3.3V rail current.
   *
   * @return the 3.3V rail current
   */
  static wpi::units::ampere_t GetUserCurrent3V3();

  /**
   * Define the 3.3V rail current.
   *
   * @param userCurrent3V3 the new current
   */
  static void SetUserCurrent3V3(wpi::units::ampere_t userCurrent3V3);

  /**
   * Register a callback to be run whenever the 3.3V rail active state changes.
   *
   * @param callback the callback
   * @param initialNotify whether the callback should be called with the
   *                      initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterUserActive3V3Callback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the 3.3V rail active state.
   *
   * @return true if the 3.3V rail is active
   */
  static bool GetUserActive3V3();

  /**
   * Set the 3.3V rail active state.
   *
   * @param userActive3V3 true to make rail active
   */
  static void SetUserActive3V3(bool userActive3V3);

  /**
   * Register a callback to be run whenever the 3.3V rail number of faults
   * changes.
   *
   * @param callback the callback
   * @param initialNotify whether the callback should be called with the
   *                      initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterUserFaults3V3Callback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the 3.3V rail number of faults.
   *
   * @return number of faults
   */
  static int GetUserFaults3V3();

  /**
   * Set the 3.3V rail number of faults.
   *
   * @param userFaults3V3 number of faults
   */
  static void SetUserFaults3V3(int userFaults3V3);

  /**
   * Register a callback to be run whenever the brownout voltage changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterBrownoutVoltageCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Measure the brownout voltage.
   *
   * @return the brownout voltage
   */
  static wpi::units::volt_t GetBrownoutVoltage();

  /**
   * Define the brownout voltage.
   *
   * @param brownoutVoltage the new voltage
   */
  static void SetBrownoutVoltage(wpi::units::volt_t brownoutVoltage);

  /**
   * Register a callback to be run whenever the brownout recovery voltage
   * changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterBrownoutRecoveryVoltageCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Measure the brownout recovery voltage.
   *
   * @return the brownout recovery voltage
   */
  static wpi::units::volt_t GetBrownoutRecoveryVoltage();

  /**
   * Define the brownout recovery voltage.
   *
   * @param brownoutRecoveryVoltage the new voltage
   */
  static void SetBrownoutRecoveryVoltage(
      wpi::units::volt_t brownoutRecoveryVoltage);

  /**
   * Register a callback to be run whenever the mode of a CAN bus changes.
   *
   * @param busId the bus ID (CAN_S0 to CAN_S4)
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterCANBusModeCallback(
      CANPort busId, NotifyCallback callback, bool initialNotify);

  /**
   * Get the mode of a CAN bus.
   *
   * @param busId the bus ID (CAN_S0 to CAN_S4)
   * @return the mode of the CAN bus
   */
  static CANBusMode GetCANBusMode(CANPort busId);

  /**
   * Define the mode of a CAN bus.
   *
   * @param busId the bus ID (CAN_S0 to CAN_S4)
   * @param mode the new mode
   */
  static void SetCANBusMode(CANPort busId, CANBusMode mode);

  /**
   * Register a callback to be run whenever the cpu temp changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterCPUTempCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the cpu temp.
   *
   * @return the cpu temp.
   */
  static wpi::units::celsius_t GetCPUTemp();

  /**
   * Define the cpu temp.
   *
   * @param cpuTemp the new cpu temp.
   */
  static void SetCPUTemp(wpi::units::celsius_t cpuTemp);

  /**
   * Register a callback to be run whenever the CPU utilization changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterCPUUtilizationCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the CPU utilization.
   *
   * @return the CPU utilization as a percentage (0-100)
   */
  static double GetCPUUtilization();

  /**
   * Define the CPU utilization.
   *
   * @param cpuUtilization the new value
   */
  static void SetCPUUtilization(double cpuUtilization);

  /**
   * Register a callback to be run whenever the available RAM changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterRAMAvailableCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the available RAM.
   *
   * @return the available RAM in bytes
   */
  static int64_t GetRAMAvailable();

  /**
   * Define the available RAM.
   *
   * @param ramAvailable the new value
   */
  static void SetRAMAvailable(int64_t ramAvailable);

  /**
   * Register a callback to be run whenever the available storage changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterStorageAvailableCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the available storage.
   *
   * @return the available storage in bytes
   */
  static int64_t GetStorageAvailable();

  /**
   * Define the available storage.
   *
   * @param storageAvailable the new value
   */
  static void SetStorageAvailable(int64_t storageAvailable);

  /**
   * Register a callback to be run whenever the brownout count changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterBrownoutCountCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the brownout count.
   *
   * @return the number of brownouts
   */
  static int32_t GetBrownoutCount();

  /**
   * Define the brownout count.
   *
   * @param brownoutCount the new value
   */
  static void SetBrownoutCount(int32_t brownoutCount);

  /**
   * Register a callback to be run whenever the team number changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  static std::unique_ptr<CallbackStore> RegisterTeamNumberCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the team number.
   *
   * @return the team number.
   */
  static int32_t GetTeamNumber();

  /**
   * Set the team number.
   *
   * @param teamNumber the new team number.
   */
  static void SetTeamNumber(int32_t teamNumber);

  /**
   * Get the serial number.
   *
   * @return The serial number.
   */
  static std::string GetSerialNumber();

  /**
   * Set the serial number.
   *
   * @param serialNumber The serial number.
   */
  static void SetSerialNumber(std::string_view serialNumber);

  /**
   * Reset all simulation data.
   */
  static void ResetData();
};
}  // namespace wpi::sim
