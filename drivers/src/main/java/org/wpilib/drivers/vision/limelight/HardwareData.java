// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** Camera hardware and system stats. */
public class HardwareData {
  /** Creates an empty HardwareData. */
  public HardwareData() {}

  /** CPU temperature in degrees Celsius. */
  public double cpuTempCelsius;

  /** CPU usage percentage. */
  public double cpuUsagePercent;

  /** RAM usage percentage. */
  public double ramUsagePercent;

  /** Camera frame rate in frames per second. */
  public double fps;

  /** Free disk space in MB. */
  public long diskFreeMB;

  /** Total disk space in MB. */
  public long diskTotalMB;

  /** Camera sensor ID. */
  public String cameraId = "";

  /** True if an AI accelerator is present. */
  public boolean accelPresent;

  /** AI accelerator type. */
  public String accelType = "";

  /** AI accelerator temperature in degrees Celsius. */
  public double accelTempCelsius;

  /** AI accelerator power draw in watts. */
  public double accelPowerWatts;

  /** True if the AI accelerator is throttling. */
  public boolean accelThrottling;
}
