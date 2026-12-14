// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.math.geometry.Pose3d;

/** An AprilTag/fiducial target. */
public class FiducialTarget extends LimelightTarget {
  FiducialTarget() {}

  /** Fiducial/AprilTag ID. */
  public int fiducialId;

  /** Fiducial family (e.g. "36h11") */
  public String family = "";

  /** Target skew values. */
  public double[] skew = new double[0];

  /** Pose ambiguity. Lower is better. Values above 0.7 are usually not reliable */
  public double ambiguity;

  /** True if this tag contributed to pose estimation. */
  public boolean fielded;

  /** Camera pose in target space. */
  public Pose3d cameraPoseTargetSpace = Pose3d.ZERO;

  /** Target pose in camera space. */
  public Pose3d targetPoseCameraSpace = Pose3d.ZERO;

  /** Target pose in robot space. */
  public Pose3d targetPoseRobotSpace = Pose3d.ZERO;

  /** Robot pose in target space. */
  public Pose3d robotPoseTargetSpace = Pose3d.ZERO;

  /** MegaTag1 robot pose in field space from this tag only. */
  public Pose3d robotPoseFieldSpace = Pose3d.ZERO;

  /** MegaTag2 robot pose in field space from this tag only. */
  public Pose3d robotPoseFieldSpaceMT2 = Pose3d.ZERO;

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
    return targetPoseCameraSpace.getTranslation().getNorm();
  }

  /**
   * Returns 3D distance from the robot center to this tag in meters.
   *
   * @return 3D distance from the robot center to this tag in meters
   */
  public double getDistanceToRobot() {
    return targetPoseRobotSpace.getTranslation().getNorm();
  }
}
