// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.system;

import static org.wpilib.units.Units.Amps;
import static org.wpilib.units.Units.Celsius;
import static org.wpilib.units.Units.Nanoseconds;
import static org.wpilib.units.Units.Volts;

import java.util.function.LongSupplier;
import org.wpilib.hardware.bus.CANBusMode;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.HALUtil;
import org.wpilib.hardware.hal.PowerJNI;
import org.wpilib.hardware.hal.can.CANJNI;
import org.wpilib.hardware.hal.can.CANStatus;
import org.wpilib.units.measure.Current;
import org.wpilib.units.measure.Temperature;
import org.wpilib.units.measure.Time;
import org.wpilib.units.measure.Voltage;

/** Contains functions for Systemcore functionality. */
public final class RobotController {
  private static LongSupplier m_timeSource = RobotController::getMonotonicTime;

  private RobotController() {
    throw new UnsupportedOperationException("This is a utility class!");
  }

  /**
   * Return the serial number of the Systemcore.
   *
   * @return The serial number of the Systemcore.
   */
  public static String getSerialNumber() {
    return HALUtil.getSerialNumber();
  }

  /**
   * Returns the team number configured for the robot controller.
   *
   * @return team number, or 0 if not found.
   */
  public static int getTeamNumber() {
    return HALUtil.getTeamNumber();
  }

  /**
   * Sets a new source to provide the clock time in nanoseconds. Changing this affects the return
   * value of {@code getTime} in Java.
   *
   * @param supplier Function to return the time in nanoseconds.
   */
  public static void setTimeSource(LongSupplier supplier) {
    m_timeSource = supplier;
  }

  /**
   * Read the nanosecond timestamp. By default, the time is based on the monotonic clock. However,
   * the return value of this method may be modified to use any time base, including non-monotonic
   * and non-continuous time bases.
   *
   * @return The current time in nanoseconds.
   */
  public static long getTime() {
    return m_timeSource.getAsLong();
  }

  /**
   * Read the nanosecond timestamp. By default, the time is based on the monotonic clock. However,
   * the return value of this method may be modified to use any time base, including non-monotonic
   * and non-continuous time bases.
   *
   * @return The current time in a measure.
   */
  public static Time getMeasureTime() {
    return Nanoseconds.of(m_timeSource.getAsLong());
  }

  /**
   * Read the nanosecond monotonic timer.
   *
   * @return The current monotonic time in nanoseconds.
   */
  public static long getMonotonicTime() {
    return HALUtil.getMonotonicTime();
  }

  /**
   * Read the nanosecond monotonic timer in a measure.
   *
   * @return The current monotonic time in a measure.
   */
  public static Time getMeasureMonotonicTime() {
    return Nanoseconds.of(HALUtil.getMonotonicTime());
  }

  /**
   * Read the battery voltage.
   *
   * @return The battery voltage in Volts.
   */
  public static double getBatteryVoltage() {
    return PowerJNI.getVinVoltage();
  }

  /**
   * Read the battery voltage in a measure.
   *
   * @return The battery voltage in a measure.
   */
  public static Voltage getMeasureBatteryVoltage() {
    return Volts.of(PowerJNI.getVinVoltage());
  }

  /**
   * Gets a value indicating whether the outputs are enabled. The outputs may be disabled if the
   * robot is disabled or e-stopped, the watchdog has expired, or if the Systemcore browns out.
   *
   * @return True if the outputs are enabled.
   */
  public static boolean isSysActive() {
    return HAL.getSystemActive();
  }

  /**
   * Check if the system is browned out.
   *
   * @return True if the system is browned out
   */
  public static boolean isBrownedOut() {
    return HAL.getBrownedOut();
  }

  /**
   * Gets the number of times the system has been disabled due to communication errors with the
   * Driver Station.
   *
   * @return number of disables due to communication errors.
   */
  public static int getCommsDisableCount() {
    return HAL.getCommsDisableCount();
  }

  /**
   * Gets the current state of the Robot Signal Light (RSL).
   *
   * @return The current state of the RSL- true if on, false if off
   */
  public static boolean getRSLState() {
    return HAL.getRSLState();
  }

  /**
   * Gets if the system time is valid.
   *
   * @return True if the system time is valid, false otherwise
   */
  public static boolean isSystemTimeValid() {
    return HAL.getSystemTimeValid();
  }

  /**
   * Get the voltage of the 3.3V rail.
   *
   * @return The controller 3.3V rail voltage value in Volts
   */
  public static double getVoltage3V3() {
    return PowerJNI.getUserVoltage3V3();
  }

  /**
   * Get the voltage in a measure of the 3.3V rail.
   *
   * @return The controller 3.3V rail voltage value in a measure.
   */
  public static Voltage getMeasureVoltage3V3() {
    return Volts.of(PowerJNI.getUserVoltage3V3());
  }

  /**
   * Get the current output of the 3.3V rail.
   *
   * @return The controller 3.3V rail output current value in Amps
   */
  public static double getCurrent3V3() {
    return PowerJNI.getUserCurrent3V3();
  }

  /**
   * Get the current output in a measure of the 3.3V rail.
   *
   * @return The controller 3.3V rail output current value in a measure.
   */
  public static Current getMeasureCurrent3V3() {
    return Amps.of(PowerJNI.getUserCurrent3V3());
  }

  /**
   * Enables or disables the 3.3V rail.
   *
   * @param enabled whether to enable the 3.3V rail.
   */
  public static void setEnabled3V3(boolean enabled) {
    PowerJNI.setUserEnabled3V3(enabled);
  }

  /**
   * Get the enabled state of the 3.3V rail. The rail may be disabled due to a controller brownout,
   * a short circuit on the rail, or controller over-voltage.
   *
   * @return The controller 3.3V rail enabled value
   */
  public static boolean getEnabled3V3() {
    return PowerJNI.getUserActive3V3();
  }

  /**
   * Get the count of the total current faults on the 3.3V rail since the code started.
   *
   * @return The number of faults
   */
  public static int getFaultCount3V3() {
    return PowerJNI.getUserCurrentFaults3V3();
  }

  /** Reset the overcurrent fault counters for all user rails to 0. */
  public static void resetRailFaultCounts() {
    PowerJNI.resetUserCurrentFaults();
  }

  /**
   * Set the voltages where the robot will enter and recover from brownout.
   *
   * <p>The brownout voltage must be between 5 V and 8 V, inclusive. The recovery voltage must be no
   * greater than 8.5 V and at least 0.5 V above the brownout voltage.
   *
   * @param brownoutVoltage the voltage where the robot will enter brownout
   * @param recoveryVoltage the voltage where the robot will recover from brownout
   */
  public static void setBrownoutVoltages(double brownoutVoltage, double recoveryVoltage) {
    PowerJNI.setBrownoutVoltages(brownoutVoltage, recoveryVoltage);
  }

  /**
   * Set the voltages in measures where the robot will enter and recover from brownout.
   *
   * <p>The brownout voltage must be between 5 V and 8 V, inclusive. The recovery voltage must be no
   * greater than 8.5 V and at least 0.5 V above the brownout voltage.
   *
   * @param brownoutVoltage the voltage where the robot will enter brownout
   * @param recoveryVoltage the voltage where the robot will recover from brownout
   */
  public static void setBrownoutVoltages(Voltage brownoutVoltage, Voltage recoveryVoltage) {
    PowerJNI.setBrownoutVoltages(
        brownoutVoltage.baseUnitMagnitude(), recoveryVoltage.baseUnitMagnitude());
  }

  /**
   * Get the current CPU temperature in degrees Celsius.
   *
   * @return current CPU temperature in degrees Celsius
   */
  public static double getCPUTemp() {
    return PowerJNI.getCPUTemp();
  }

  /**
   * Get the current CPU temperature in a measure.
   *
   * @return current CPU temperature in a measure.
   */
  public static Temperature getMeasureCPUTemp() {
    return Celsius.of(PowerJNI.getCPUTemp());
  }

  /**
   * Get the current status of the CAN bus.
   *
   * @param busId The bus ID
   * @return The status of the CAN bus
   */
  public static CANStatus getCANStatus(CANPort busId) {
    CANStatus status = new CANStatus();
    CANJNI.getCANStatus(busId.value, status);
    return status;
  }

  /**
   * Set the mode of a Systemcore CAN bus and wait for the bus to come back up.
   *
   * <p>Call this at startup, before using devices on the bus. Buses start on classic CAN every
   * boot. Throws if the bus is owned by a device or a vendor library.
   *
   * @param busId The bus ID (CAN_S0 to CAN_S4)
   * @param mode {@link CANBusMode#CLASSIC} or {@link CANBusMode#FD_5M}
   */
  public static void setCANBusMode(CANPort busId, CANBusMode mode) {
    CANJNI.setCANBusMode(busId.value, mode.value);
  }

  /**
   * Get the mode of a Systemcore CAN bus.
   *
   * @param busId The bus ID (CAN_S0 to CAN_S4)
   * @return The mode of the CAN bus
   */
  public static CANBusMode getCANBusMode(CANPort busId) {
    return CANBusMode.fromValue(CANJNI.getCANBusMode(busId.value));
  }
}
