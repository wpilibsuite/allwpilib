// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.math.geometry.Pose3d;

/** An AprilTag/fiducial target. */
public class FiducialTarget extends LimelightTarget {
  /** Creates an empty FiducialTarget. */
  public FiducialTarget() {}

  /** Fiducial/AprilTag ID. */
  public int fiducialId;

  /** Fiducial family (e.g. "36h11") */
  public String family = "";

  /** Target skew values. */
  public double[] skew = Limelight.EMPTY;

  /** Pose ambiguity. Lower is better. Values above 0.7 are usually not reliable */
  public double ambiguity;

  /** True if this tag contributed to pose estimation. */
  public boolean fielded;

  double[] cameraPoseTargetSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] targetPoseCameraSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] targetPoseRobotSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] robotPoseTargetSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] robotPoseFieldSpace = new double[Limelight.POSE_ARRAY_LENGTH];
  double[] robotPoseFieldSpaceMT2 = new double[Limelight.POSE_ARRAY_LENGTH];

  /** Corner noise in pixels, or -1 if unavailable. */
  public double cornerNoisePixels = -1;

  /** Number of frames behind {@link #cornerNoisePixels}. */
  public int cornerNoiseFrameCount;

  /** Tilt uncertainty in degrees, or -1 if unavailable. */
  public double tiltSigmaDegrees = -1;

  /**
   * Returns 3D distance from the camera to this tag in meters.
   *
   * @return 3D distance from the camera to this tag in meters
   */
  public double getDistanceToCamera() {
    return distance3d(targetPoseCameraSpace);
  }

  /**
   * Returns 3D distance from the robot center to this tag in meters.
   *
   * @return 3D distance from the robot center to this tag in meters
   */
  public double getDistanceToRobot() {
    return distance3d(targetPoseRobotSpace);
  }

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
   * Returns MegaTag1 robot pose in field space from this tag only.
   *
   * @return MegaTag1 robot pose in field space.
   */
  public Pose3d getRobotPoseFieldSpace() {
    return Limelight.toPose3d(robotPoseFieldSpace);
  }

  /**
   * Returns MegaTag2 robot pose in field space from this tag only.
   *
   * @return MegaTag2 robot pose in field space.
   */
  public Pose3d getRobotPoseFieldSpaceMT2() {
    return Limelight.toPose3d(robotPoseFieldSpaceMT2);
  }

  private static double distance3d(double[] pose) {
    if (pose == null || pose.length < 3) {
      return 0;
    }
    return Math.sqrt(pose[0] * pose[0] + pose[1] * pose[1] + pose[2] * pose[2]);
  }
}
