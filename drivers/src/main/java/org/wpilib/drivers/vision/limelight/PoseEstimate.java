// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.linalg.Vector;
import org.wpilib.math.numbers.N3;

/** A robot pose estimate with the metadata needed for pose-estimator fusion. */
public class PoseEstimate {
  /** Estimated 2D robot pose on the field. */
  public Pose2d pose = new Pose2d();

  /**
   * Latency-compensated capture timestamp in the local NetworkTables timebase. Pass this value
   * directly to {@code addVisionMeasurement} in WPILib.
   */
  public double timestampSeconds;

  /** Total latency (capture + targeting) in milliseconds. */
  public double latencyMillis;

  /** Camera-reported botpose tag count, telemetry only. */
  public int reportedTagCount;

  /** Number of fielded tags. Used for validity, filtering, and standard deviation scaling. */
  public int fieldedTagCount;

  /** Max distance between contributing tags in meters. */
  public double tagSpanMeters;

  /** Average distance to contributing tags in meters. */
  public double avgTagDistanceMeters;

  /** Average area of contributing tags (percentage of image). */
  public double avgTagAreaPercent;

  /**
   * Fusion-ready standard deviations [x meters, y meters, theta radians]. Pass this value as the
   * third argument to {@code addVisionMeasurement}.
   */
  public Vector<N3> stdDevs =
      VecBuilder.fill(
          PoseEstimateConfig.UNTRUSTED, PoseEstimateConfig.UNTRUSTED, PoseEstimateConfig.UNTRUSTED);

  /**
   * Standard deviations [x, y, z, roll, pitch, yaw] reported by the camera. Telemetry only; use
   * {@link #stdDevs} for fusion.
   */
  public double[] reportedStdDevs = new double[6];

  /** The fiducials visible in this frame. */
  public FiducialTarget[] rawFiducials = new FiducialTarget[0];

  /** Which pose estimate output this is (origin + algorithm). */
  public PoseEstimateType type = PoseEstimateType.MT1_WPIBLUE;

  /** Frame index reported by the source camera. Resets if the camera restarts. */
  public long frameIndex = -1;

  /**
   * OR of the {@link PoseEstimateConfig} REJECT_* flags for every check this estimate failed (0 =
   * accepted). Decode with {@link PoseEstimateConfig#describeRejection}.
   */
  public int rejectionFlags;

  /** Creates an empty default pose estimate. */
  public PoseEstimate() {}

  /**
   * Returns the visible fiducials that contributed to pose estimation.
   *
   * @return Visible fiducials with {@link FiducialTarget#fielded} set
   */
  public FiducialTarget[] getFieldedFiducials() {
    int count = 0;
    for (FiducialTarget fiducial : rawFiducials) {
      if (fiducial.fielded) {
        count++;
      }
    }
    FiducialTarget[] out = new FiducialTarget[count];
    int i = 0;
    for (FiducialTarget fiducial : rawFiducials) {
      if (fiducial.fielded) {
        out[i++] = fiducial;
      }
    }
    return out;
  }

  /**
   * Returns true if this estimate was produced by the MegaTag2 algorithm.
   *
   * @return True if MegaTag2
   */
  public boolean isMT2() {
    return type == PoseEstimateType.MT2_WPIBLUE
        || type == PoseEstimateType.MT2_WPIRED
        || type == PoseEstimateType.MT2_CENTERED;
  }

  /**
   * Returns true if at least one fielded tag produced this estimate and no check rejected it.
   *
   * @return True if valid and accepted
   */
  public boolean isValid() {
    return fieldedTagCount > 0 && rejectionFlags == 0;
  }

  @Override
  public String toString() {
    return String.format(
        "PoseEstimate(%s x=%.2f y=%.2f deg=%.1f fieldedTags=%d reportedTags=%d "
            + "avgDist=%.2f ts=%.3f%s)",
        type,
        pose.getX(),
        pose.getY(),
        pose.getRotation().getDegrees(),
        fieldedTagCount,
        reportedTagCount,
        avgTagDistanceMeters,
        timestampSeconds,
        rejectionFlags != 0
            ? " REJECTED:" + PoseEstimateConfig.describeRejection(rejectionFlags)
            : "");
  }
}
