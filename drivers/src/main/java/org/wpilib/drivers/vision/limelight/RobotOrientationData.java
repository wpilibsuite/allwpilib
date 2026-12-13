// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** The robot-orientation state the camera is using for MegaTag2. */
public class RobotOrientationData {
  /** Creates an empty RobotOrientationData. */
  public RobotOrientationData() {}

  /** Active IMU mode ({@link IMUMode#UNKNOWN} before the first frame). */
  public IMUMode imuMode = IMUMode.UNKNOWN;

  /** IMU assist alpha. */
  public double alpha;

  /** Last interpolated robot yaw used for botpose, in degrees. */
  public double interpolatedYawDegrees;
}
