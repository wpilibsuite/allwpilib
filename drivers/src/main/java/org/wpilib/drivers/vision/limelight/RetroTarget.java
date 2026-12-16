// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.math.geometry.Pose3d;

/** A color/retroreflective target. */
public class RetroTarget extends LimelightTarget {
  RetroTarget() {}

  /** Camera pose in target space. */
  public Pose3d cameraPoseTargetSpace = Pose3d.ZERO;

  /** Target pose in camera space. */
  public Pose3d targetPoseCameraSpace = Pose3d.ZERO;

  /** Target pose in robot space. */
  public Pose3d targetPoseRobotSpace = Pose3d.ZERO;

  /** Robot pose in target space. */
  public Pose3d robotPoseTargetSpace = Pose3d.ZERO;

  /** Robot pose in field space. */
  public Pose3d robotPoseFieldSpace = Pose3d.ZERO;
}
