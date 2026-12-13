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
  public final Pose2d pose;

  /**
   * Latency-compensated capture timestamp in the local NetworkTables timebase. Pass this value
   * directly to {@code addVisionMeasurement} in WPILib.
   */
  public final double timestampSeconds;

  /** Total latency (capture + targeting) in milliseconds. */
  public final double latencyMillis;

  /** Camera-reported botpose tag count, telemetry only. */
  public final int reportedTagCount;

  /** Number of fielded tags. Used for validity, filtering, and standard deviation scaling. */
  public final int fieldedTagCount;

  /** Max distance between contributing tags in meters. */
  public final double tagSpanMeters;

  /** Average distance to contributing tags in meters. */
  public final double avgTagDistanceMeters;

  /** Average area of contributing tags (percentage of image). */
  public final double avgTagAreaPercent;

  /**
   * Fusion-ready standard deviations [x meters, y meters, theta radians]. Pass this value as the
   * third argument to {@code addVisionMeasurement}.
   */
  public final Vector<N3> stdDevs;

  /**
   * Standard deviations [x, y, z, roll, pitch, yaw] reported by the camera. Telemetry only; use
   * {@link #stdDevs} for fusion.
   */
  public final double[] reportedStdDevs;

  /** The fiducials visible in this frame. */
  public final FiducialTarget[] rawFiducials;

  /** Which pose estimate output this is (origin + algorithm). */
  public final PoseEstimateType type;

  /** Frame index reported by the source camera. Resets if the camera restarts. */
  public final long frameIndex;

  /**
   * OR of the {@link PoseEstimateConfig} REJECT_* flags for every check this estimate failed (0 =
   * accepted). Decode with {@link PoseEstimateConfig#describeRejection}.
   */
  public final int rejectionFlags;

  /** Creates an empty default pose estimate. */
  public PoseEstimate() {
    this(new Builder());
  }

  PoseEstimate(Builder b) {
    this.pose = b.pose;
    this.timestampSeconds = b.timestampSeconds;
    this.latencyMillis = b.latencyMillis;
    this.reportedTagCount = b.reportedTagCount;
    this.fieldedTagCount = b.fieldedTagCount;
    this.tagSpanMeters = b.tagSpanMeters;
    this.avgTagDistanceMeters = b.avgTagDistanceMeters;
    this.avgTagAreaPercent = b.avgTagAreaPercent;
    this.stdDevs = b.stdDevs;
    this.reportedStdDevs = b.reportedStdDevs;
    this.rawFiducials = b.rawFiducials;
    this.type = b.type;
    this.frameIndex = b.frameIndex;
    this.rejectionFlags = b.rejectionFlags;
  }

  static final class Builder {
    Pose2d pose = new Pose2d();
    double timestampSeconds;
    double latencyMillis;
    int reportedTagCount;
    int fieldedTagCount;
    double tagSpanMeters;
    double avgTagDistanceMeters;
    double avgTagAreaPercent;
    Vector<N3> stdDevs =
        VecBuilder.fill(
            PoseEstimateConfig.UNTRUSTED,
            PoseEstimateConfig.UNTRUSTED,
            PoseEstimateConfig.UNTRUSTED);
    double[] reportedStdDevs = new double[Limelight.POSE_ARRAY_LENGTH];
    FiducialTarget[] rawFiducials = new FiducialTarget[0];
    PoseEstimateType type = PoseEstimateType.MT1_WPIBLUE;
    long frameIndex = -1;
    int rejectionFlags;

    PoseEstimate build() {
      return new PoseEstimate(this);
    }
  }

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
    return Limelight.usesMT2(type);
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
