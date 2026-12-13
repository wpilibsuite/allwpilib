// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** The state of the camera's internal IMU. */
public class IMUData {
  /** Creates an empty IMUData. */
  public IMUData() {}

  /** Orientation quaternion [w, x, y, z]. */
  public double[] quaternion = {1, 0, 0, 0};

  /** Final fused robot yaw in degrees, the value MegaTag2 uses (includes yawOffsetDegrees). */
  public double robotYawDegrees;

  /** Yaw offset in degrees currently applied to the internal IMU. */
  public double yawOffsetDegrees;

  /** Internal IMU roll in degrees. */
  public double rollDegrees;

  /** Internal IMU pitch in degrees. */
  public double pitchDegrees;

  /** Raw internal IMU yaw in degrees (before yawOffsetDegrees, see {@link #robotYawDegrees}). */
  public double yawDegrees;

  /** Gyro angular velocity about X in degrees per second. */
  public double gyroXDegreesPerSecond;

  /** Gyro angular velocity about Y in degrees per second. */
  public double gyroYDegreesPerSecond;

  /** Gyro angular velocity about Z in degrees per second. */
  public double gyroZDegreesPerSecond;

  /** Accelerometer X (forward) axis. */
  public double accelX;

  /** Accelerometer Y (left) axis. */
  public double accelY;

  /** Accelerometer Z (up) axis. */
  public double accelZ;
}
