// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.math.geometry.Pose3d;

/** A color/retroreflective target. */
public class RetroTarget extends LimelightTarget {
  /** Creates an empty RetroTarget. */
  public RetroTarget() {}

  double[] cameraPoseTargetSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] targetPoseCameraSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] targetPoseRobotSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] robotPoseTargetSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] robotPoseFieldSpace = new double[Limelight.POSE_ARRAY_LENGTH];

  /**
   * Returns camera pose in target space as a Pose3d.
   *
   * @return Camera pose in target space as a Pose3d
   */
  public Pose3d getCameraPoseTargetSpace() {
    return Limelight.toPose3d(cameraPoseTargetSpace);
  }

  /**
   * Returns target pose in camera space as a Pose3d.
   *
   * @return Target pose in camera space as a Pose3d
   */
  public Pose3d getTargetPoseCameraSpace() {
    return Limelight.toPose3d(targetPoseCameraSpace);
  }

  /**
   * Returns target pose in robot space as a Pose3d.
   *
   * @return Target pose in robot space as a Pose3d
   */
  public Pose3d getTargetPoseRobotSpace() {
    return Limelight.toPose3d(targetPoseRobotSpace);
  }

  /**
   * Returns robot pose in target space as a Pose3d.
   *
   * @return Robot pose in target space as a Pose3d
   */
  public Pose3d getRobotPoseTargetSpace() {
    return Limelight.toPose3d(robotPoseTargetSpace);
  }

  /**
   * Returns robot pose in field space as a Pose3d.
   *
   * @return Robot pose in field space as a Pose3d
   */
  public Pose3d getRobotPoseFieldSpace() {
    return Limelight.toPose3d(robotPoseFieldSpace);
  }
}
