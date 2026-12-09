// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import org.wpilib.hardware.bus.CANBusMode;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.simulation.NotifyCallback;
import org.wpilib.hardware.hal.simulation.SystemcoreDataJNI;

/** A utility class to control a simulated Systemcore. */
public final class SystemcoreSim {
  private SystemcoreSim() {
    // Utility class
  }

  /**
   * Register a callback to be run whenever the Vin voltage changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerVInVoltageCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerVInVoltageCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelVInVoltageCallback);
  }

  /**
   * Measure the Vin voltage.
   *
   * @return the Vin voltage
   */
  public static double getVInVoltage() {
    return SystemcoreDataJNI.getVInVoltage();
  }

  /**
   * Define the Vin voltage.
   *
   * @param vInVoltage the new voltage
   */
  public static void setVInVoltage(double vInVoltage) {
    SystemcoreDataJNI.setVInVoltage(vInVoltage);
  }

  /**
   * Register a callback to be run whenever the 3.3V rail current changes.
   *
   * @param callback the callback
   * @param initialNotify whether the callback should be called with the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerUserCurrent3V3Callback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerUserCurrent3V3Callback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelUserCurrent3V3Callback);
  }

  /**
   * Measure the 3.3V rail current.
   *
   * @return the 3.3V rail current
   */
  public static double getUserCurrent3V3() {
    return SystemcoreDataJNI.getUserCurrent3V3();
  }

  /**
   * Define the 3.3V rail current.
   *
   * @param userCurrent3V3 the new current
   */
  public static void setUserCurrent3V3(double userCurrent3V3) {
    SystemcoreDataJNI.setUserCurrent3V3(userCurrent3V3);
  }

  /**
   * Register a callback to be run whenever the 3.3V rail active state changes.
   *
   * @param callback the callback
   * @param initialNotify whether the callback should be called with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerUserActive3V3Callback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerUserActive3V3Callback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelUserActive3V3Callback);
  }

  /**
   * Get the 3.3V rail active state.
   *
   * @return true if the 3.3V rail is active
   */
  public static boolean getUserActive3V3() {
    return SystemcoreDataJNI.getUserActive3V3();
  }

  /**
   * Set the 3.3V rail active state.
   *
   * @param userActive3V3 true to make rail active
   */
  public static void setUserActive3V3(boolean userActive3V3) {
    SystemcoreDataJNI.setUserActive3V3(userActive3V3);
  }

  /**
   * Register a callback to be run whenever the 3.3V rail number of faults changes.
   *
   * @param callback the callback
   * @param initialNotify whether the callback should be called with the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerUserFaults3V3Callback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerUserFaults3V3Callback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelUserFaults3V3Callback);
  }

  /**
   * Get the 3.3V rail number of faults.
   *
   * @return number of faults
   */
  public static int getUserFaults3V3() {
    return SystemcoreDataJNI.getUserFaults3V3();
  }

  /**
   * Set the 3.3V rail number of faults.
   *
   * @param userFaults3V3 number of faults
   */
  public static void setUserFaults3V3(int userFaults3V3) {
    SystemcoreDataJNI.setUserFaults3V3(userFaults3V3);
  }

  /**
   * Register a callback to be run whenever the Brownout voltage changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerBrownoutVoltageCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerBrownoutVoltageCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelBrownoutVoltageCallback);
  }

  /**
   * Measure the Brownout voltage.
   *
   * @return the Brownout voltage
   */
  public static double getBrownoutVoltage() {
    return SystemcoreDataJNI.getBrownoutVoltage();
  }

  /**
   * Define the Brownout voltage.
   *
   * @param vInVoltage the new voltage
   */
  public static void setBrownoutVoltage(double vInVoltage) {
    SystemcoreDataJNI.setBrownoutVoltage(vInVoltage);
  }

  /**
   * Register a callback to be run whenever the brownout recovery voltage changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerBrownoutRecoveryVoltageCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerBrownoutRecoveryVoltageCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelBrownoutRecoveryVoltageCallback);
  }

  /**
   * Measure the brownout recovery voltage.
   *
   * @return the brownout recovery voltage
   */
  public static double getBrownoutRecoveryVoltage() {
    return SystemcoreDataJNI.getBrownoutRecoveryVoltage();
  }

  /**
   * Define the brownout recovery voltage.
   *
   * @param brownoutRecoveryVoltage the new voltage
   */
  public static void setBrownoutRecoveryVoltage(double brownoutRecoveryVoltage) {
    SystemcoreDataJNI.setBrownoutRecoveryVoltage(brownoutRecoveryVoltage);
  }

  /**
   * Register a callback to be run whenever the mode of a CAN bus changes.
   *
   * @param busId the bus ID (CAN_S0 to CAN_S4)
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerCANBusModeCallback(
      CANPort busId, NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerCANBusModeCallback(busId.value, callback, initialNotify);
    return new CallbackStore(busId.value, uid, SystemcoreDataJNI::cancelCANBusModeCallback);
  }

  /**
   * Get the mode of a CAN bus.
   *
   * @param busId the bus ID (CAN_S0 to CAN_S4)
   * @return the mode of the CAN bus
   */
  public static CANBusMode getCANBusMode(CANPort busId) {
    return CANBusMode.fromValue(SystemcoreDataJNI.getCANBusMode(busId.value));
  }

  /**
   * Define the mode of a CAN bus.
   *
   * @param busId the bus ID (CAN_S0 to CAN_S4)
   * @param mode the new mode
   */
  public static void setCANBusMode(CANPort busId, CANBusMode mode) {
    SystemcoreDataJNI.setCANBusMode(busId.value, mode.value);
  }

  /**
   * Register a callback to be run whenever the cpu temp changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerCPUTempCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerCPUTempCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelCPUTempCallback);
  }

  /**
   * Get the cpu temp.
   *
   * @return the cpu temp.
   */
  public static double getCPUTemp() {
    return SystemcoreDataJNI.getCPUTemp();
  }

  /**
   * Set the cpu temp.
   *
   * @param cpuTemp the new cpu temp.
   */
  public static void setCPUTemp(double cpuTemp) {
    SystemcoreDataJNI.setCPUTemp(cpuTemp);
  }

  /**
   * Register a callback to be run whenever the CPU utilization changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerCPUUtilizationCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerCPUUtilizationCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelCPUUtilizationCallback);
  }

  /**
   * Get the CPU utilization.
   *
   * @return the CPU utilization as a percentage (0-100)
   */
  public static double getCPUUtilization() {
    return SystemcoreDataJNI.getCPUUtilization();
  }

  /**
   * Set the CPU utilization.
   *
   * @param cpuUtilization the new value
   */
  public static void setCPUUtilization(double cpuUtilization) {
    SystemcoreDataJNI.setCPUUtilization(cpuUtilization);
  }

  /**
   * Register a callback to be run whenever the available RAM changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerRAMAvailableCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerRAMAvailableCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelRAMAvailableCallback);
  }

  /**
   * Get the available RAM.
   *
   * @return the available RAM in bytes
   */
  public static long getRAMAvailable() {
    return SystemcoreDataJNI.getRAMAvailable();
  }

  /**
   * Set the available RAM.
   *
   * @param ramAvailable the new value
   */
  public static void setRAMAvailable(long ramAvailable) {
    SystemcoreDataJNI.setRAMAvailable(ramAvailable);
  }

  /**
   * Register a callback to be run whenever the available storage changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerStorageAvailableCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerStorageAvailableCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelStorageAvailableCallback);
  }

  /**
   * Get the available storage.
   *
   * @return the available storage in bytes
   */
  public static long getStorageAvailable() {
    return SystemcoreDataJNI.getStorageAvailable();
  }

  /**
   * Set the available storage.
   *
   * @param storageAvailable the new value
   */
  public static void setStorageAvailable(long storageAvailable) {
    SystemcoreDataJNI.setStorageAvailable(storageAvailable);
  }

  /**
   * Register a callback to be run whenever the brownout count changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerBrownoutCountCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerBrownoutCountCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelBrownoutCountCallback);
  }

  /**
   * Get the brownout count.
   *
   * @return the number of brownouts
   */
  public static int getBrownoutCount() {
    return SystemcoreDataJNI.getBrownoutCount();
  }

  /**
   * Set the brownout count.
   *
   * @param brownoutCount the new value
   */
  public static void setBrownoutCount(int brownoutCount) {
    SystemcoreDataJNI.setBrownoutCount(brownoutCount);
  }

  /**
   * Register a callback to be run whenever the team number changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerTeamNumberCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = SystemcoreDataJNI.registerTeamNumberCallback(callback, initialNotify);
    return new CallbackStore(uid, SystemcoreDataJNI::cancelTeamNumberCallback);
  }

  /**
   * Get the team number.
   *
   * @return the team number.
   */
  public static int getTeamNumber() {
    return SystemcoreDataJNI.getTeamNumber();
  }

  /**
   * Set the team number.
   *
   * @param teamNumber the new team number.
   */
  public static void setTeamNumber(int teamNumber) {
    SystemcoreDataJNI.setTeamNumber(teamNumber);
  }

  /**
   * Get the serial number.
   *
   * @return The serial number.
   */
  public static String getSerialNumber() {
    return SystemcoreDataJNI.getSerialNumber();
  }

  /**
   * Set the serial number.
   *
   * @param serialNumber The serial number.
   */
  public static void setSerialNumber(String serialNumber) {
    SystemcoreDataJNI.setSerialNumber(serialNumber);
  }

  /** Reset all simulation data. */
  public static void resetData() {
    SystemcoreDataJNI.resetData();
  }
}
