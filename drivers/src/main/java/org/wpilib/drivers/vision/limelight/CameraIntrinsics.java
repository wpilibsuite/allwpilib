// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** The active camera intrinsics, scaled to the current processing resolution. */
public class CameraIntrinsics {
  /** Creates an empty CameraIntrinsics. */
  public CameraIntrinsics() {}

  /** True if the camera is using a custom calibration. */
  public boolean customCalibration;

  /** Horizontal field of view in degrees. */
  public double hfovDegrees;

  /** Vertical field of view in degrees. */
  public double vfovDegrees;

  /** Processing-resolution width in pixels. */
  public double resolutionWidthPixels;

  /** Processing-resolution height in pixels. */
  public double resolutionHeightPixels;

  /** Row-major 3x3 camera matrix [fx, 0, cx, 0, fy, cy, 0, 0, 1]. */
  public double[] cameraMatrix = Limelight.EMPTY;

  /** OpenCV distortion coefficients. */
  public double[] distortionCoefficients = Limelight.EMPTY;
}
