// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.annotation.NoDiscard;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.linalg.Vector;
import org.wpilib.math.numbers.N3;

/**
 * Immutable rejection filter and standard-deviation scaling configuration for pose estimates. Start
 * from {@link #defaultMT1()}, {@link #defaultMT2()}, or {@link #noFiltering()}, chain {@code with*}
 * methods (each returns a modified copy), and attach via {@link
 * Limelight#withPoseEstimateConfigMT1} or {@link Limelight#withPoseEstimateConfigMT2}.
 */
@NoDiscard("PoseEstimateConfig is immutable; use the returned copy.")
public final class PoseEstimateConfig {
  /** Rejection flag: too few contributing tags. */
  public static final int REJECT_TAG_COUNT = 1 << 0;

  /** Rejection flag: single-tag ambiguity above the configured maximum. */
  public static final int REJECT_AMBIGUITY = 1 << 1;

  /** Rejection flag: tag distance above a configured maximum. */
  public static final int REJECT_TAG_DISTANCE = 1 << 2;

  /** Rejection flag: average tag area below the configured minimum. */
  public static final int REJECT_TAG_AREA = 1 << 3;

  /** Rejection flag: pose outside the configured field bounds. */
  public static final int REJECT_FIELD_BOUNDS = 1 << 4;

  /** Rejection flag set by the library: the source envelope had a decode error. */
  public static final int REJECT_DECODE_ERROR = 1 << 5;

  /** Rejection flag set by the library: a value needed for fusion was NaN or infinite. */
  public static final int REJECT_NONFINITE = 1 << 6;

  /** Rejection flag: no usable capture timestamp. */
  public static final int REJECT_NO_TIMESTAMP = 1 << 7;

  /** Rejection flag: pose array absent, too short, or all-zero. */
  public static final int REJECT_MISSING_POSE = 1 << 8;

  /** Rejection flag: reported tag distance was zero or negative. */
  public static final int REJECT_BAD_METADATA = 1 << 9;

  /** Rejection flag: fiducials visible but none contributed to pose. */
  public static final int REJECT_NO_FIELDED_TAGS = 1 << 10;

  /** Rejection flag: live frame is older than the camera stale threshold. */
  public static final int REJECT_STALE = 1 << 11;

  private int minTagCount = 1;
  private double maxSingleTagAmbiguity = 1.0;
  private double maxSingleTagDistance = 0;
  private double maxAvgTagDistance = 0;
  private double minAvgTagArea = 0;
  private double fieldLengthMeters = 0;
  private double fieldWidthMeters = 0;
  private double fieldBoundsMarginMeters = 0.5;

  /** Creates a configuration with the default values. */
  public PoseEstimateConfig() {}

  /**
   * Creates an independent copy of another configuration (null gives defaults).
   *
   * @param other Configuration to copy.
   */
  public PoseEstimateConfig(PoseEstimateConfig other) {
    if (other == null) {
      return;
    }
    this.minTagCount = other.minTagCount;
    this.maxSingleTagAmbiguity = other.maxSingleTagAmbiguity;
    this.maxSingleTagDistance = other.maxSingleTagDistance;
    this.maxAvgTagDistance = other.maxAvgTagDistance;
    this.minAvgTagArea = other.minAvgTagArea;
    this.fieldLengthMeters = other.fieldLengthMeters;
    this.fieldWidthMeters = other.fieldWidthMeters;
    this.fieldBoundsMarginMeters = other.fieldBoundsMarginMeters;
    this.xyStdDev = other.xyStdDev;
    this.thetaStdDev = other.thetaStdDev;
    this.distanceExponent = other.distanceExponent;
    this.minScalingDistance = other.minScalingDistance;
    this.maxScalingDistance = other.maxScalingDistance;
    this.tagCountExponent = other.tagCountExponent;
    this.minXYStdDev = other.minXYStdDev;
    this.maxXYStdDev = other.maxXYStdDev;
    this.minThetaStdDev = other.minThetaStdDev;
    this.maxThetaStdDev = other.maxThetaStdDev;
  }

  /**
   * Requires at least this many fielded contributing tags (minimum 1).
   *
   * @param minTagCount Minimum contributing tag count.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withMinTagCount(int minTagCount) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.minTagCount = Math.max(1, minTagCount);
    return copy;
  }

  /**
   * Rejects single-tag estimates above this ambiguity (0-1; 1 disables).
   *
   * @param maxSingleTagAmbiguity Maximum single-tag ambiguity.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withMaxSingleTagAmbiguity(double maxSingleTagAmbiguity) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.maxSingleTagAmbiguity = Math.clamp(maxSingleTagAmbiguity, 0.0, 1.0);
    return copy;
  }

  /**
   * Rejects single-tag estimates beyond this distance in meters (0 disables).
   *
   * @param maxSingleTagDistanceMeters Maximum single-tag distance in meters.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withMaxSingleTagDistance(double maxSingleTagDistanceMeters) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.maxSingleTagDistance = Math.clamp(maxSingleTagDistanceMeters, 0.0, Double.MAX_VALUE);
    return copy;
  }

  /**
   * Rejects estimates with average tag distance above this limit in meters (0 disables).
   *
   * @param maxAvgTagDistanceMeters Maximum average tag distance in meters.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withMaxAvgTagDistance(double maxAvgTagDistanceMeters) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.maxAvgTagDistance = Math.clamp(maxAvgTagDistanceMeters, 0.0, Double.MAX_VALUE);
    return copy;
  }

  /**
   * Rejects estimates with average tag area (%) below this limit (0 disables).
   *
   * @param minAvgTagArea Minimum average tag area percentage.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withMinAvgTagArea(double minAvgTagArea) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.minAvgTagArea = Math.clamp(minAvgTagArea, 0.0, 100.0);
    return copy;
  }

  /**
   * Rejects estimates outside the configured field bounds (0 disables). For WPILib corner origins
   * the bounds are [0, fieldLengthMeters] x [0, fieldWidthMeters]; for {@link
   * PoseEstimateType#MT1_CENTERED} and {@link PoseEstimateType#MT2_CENTERED} they are centered on
   * the origin.
   *
   * @param fieldLengthMeters Field length in meters.
   * @param fieldWidthMeters Field width in meters.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withFieldBounds(double fieldLengthMeters, double fieldWidthMeters) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.fieldLengthMeters = Math.clamp(fieldLengthMeters, 0.0, Double.MAX_VALUE);
    copy.fieldWidthMeters = Math.clamp(fieldWidthMeters, 0.0, Double.MAX_VALUE);
    return copy;
  }

  /**
   * Sets margin outside field bounds in meters (default 0.5; negative insets).
   *
   * @param marginMeters Margin in meters.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withFieldBoundsMargin(double marginMeters) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.fieldBoundsMarginMeters = Math.clamp(marginMeters, -Double.MAX_VALUE, Double.MAX_VALUE);
    return copy;
  }

  void applyTo(PoseEstimate.Builder estimate) {
    estimate.stdDevs = compute(estimate);
    estimate.rejectionFlags |= evaluate(estimate);
  }

  private int evaluate(PoseEstimate.Builder estimate) {
    int flags = 0;
    double maxFieldedAmbiguity = 0;
    boolean nonFiniteAmbiguity = false;
    for (FiducialTarget fiducial : estimate.rawFiducials) {
      if (fiducial.fielded) {
        if (!Double.isFinite(fiducial.ambiguity)) {
          nonFiniteAmbiguity = true;
        } else {
          maxFieldedAmbiguity = Math.max(maxFieldedAmbiguity, fiducial.ambiguity);
        }
      }
    }
    int contributingTags = estimate.fieldedTagCount;

    if (contributingTags < minTagCount) {
      flags |= REJECT_TAG_COUNT;
    }
    if (maxSingleTagAmbiguity < 1.0
        && contributingTags == 1
        && (nonFiniteAmbiguity || maxFieldedAmbiguity > maxSingleTagAmbiguity)) {
      flags |= REJECT_AMBIGUITY;
    }
    if (maxSingleTagDistance > 0
        && contributingTags == 1
        && estimate.avgTagDistanceMeters > maxSingleTagDistance) {
      flags |= REJECT_TAG_DISTANCE;
    }
    if (maxAvgTagDistance > 0 && estimate.avgTagDistanceMeters > maxAvgTagDistance) {
      flags |= REJECT_TAG_DISTANCE;
    }
    if (minAvgTagArea > 0
        && (!Double.isFinite(estimate.avgTagAreaPercent)
            || estimate.avgTagAreaPercent < minAvgTagArea)) {
      flags |= REJECT_TAG_AREA;
    }
    if (fieldLengthMeters > 0 && fieldWidthMeters > 0) {
      double x = estimate.pose.getX();
      double y = estimate.pose.getY();
      boolean centered =
          estimate.type == PoseEstimateType.MT1_CENTERED
              || estimate.type == PoseEstimateType.MT2_CENTERED;
      double minX = centered ? -fieldLengthMeters / 2.0 : 0.0;
      double maxX = centered ? fieldLengthMeters / 2.0 : fieldLengthMeters;
      double minY = centered ? -fieldWidthMeters / 2.0 : 0.0;
      double maxY = centered ? fieldWidthMeters / 2.0 : fieldWidthMeters;
      boolean outOfBounds =
          x < minX - fieldBoundsMarginMeters
              || x > maxX + fieldBoundsMarginMeters
              || y < minY - fieldBoundsMarginMeters
              || y > maxY + fieldBoundsMarginMeters;
      if (outOfBounds) {
        flags |= REJECT_FIELD_BOUNDS;
      }
    }
    return flags;
  }

  /**
   * Formats rejection flags as pipe-separated names, or empty if accepted.
   *
   * @param flags Rejection flag bitmask.
   * @return Pipe-separated flag names, or empty string if zero.
   */
  public static String describeRejection(int flags) {
    if (flags == 0) {
      return "";
    }
    StringBuilder sb = new StringBuilder();
    for (int i = 0; i < Limelight.REJECTION_FLAGS.length; i++) {
      if ((flags & Limelight.REJECTION_FLAGS[i]) != 0) {
        if (sb.length() > 0) {
          sb.append('|');
        }
        sb.append(Limelight.REJECTION_NAMES[i]);
      }
    }
    return sb.toString();
  }

  // ---- Fusion standard deviations ----
  // xy = clamp(xyStdDev * distance^distExp / fieldedTagCount^tagExp, minXY, maxXY)

  /** A standard deviation so large that a pose estimator ignores the measurement. */
  public static final double UNTRUSTED = 9999999;

  private static final double MIN_XY_STD_DEV = 0.0001;

  /** Smallest heading standard deviation this configuration produces, in radians. */
  public static final double MIN_THETA_STD_DEV = 0.01;

  /**
   * Default MegaTag1 configuration (0.7 ambiguity, 3 m single-tag, untrusted heading).
   *
   * @return Default MegaTag1 configuration.
   */
  public static PoseEstimateConfig defaultMT1() {
    return new PoseEstimateConfig()
        .withMaxSingleTagAmbiguity(0.7)
        .withMaxSingleTagDistance(3.0)
        .withStdDevXY(0.5);
  }

  /**
   * Default MegaTag2 configuration (no acceptance gates, untrusted heading).
   *
   * @return Default MegaTag2 configuration.
   */
  public static PoseEstimateConfig defaultMT2() {
    return new PoseEstimateConfig().withStdDevXY(0.3);
  }

  /**
   * Accepts all structurally valid estimates with fixed 0.5 m XY and untrusted heading.
   *
   * @return Unfiltered configuration.
   */
  public static PoseEstimateConfig noFiltering() {
    return noFiltering(0.5, UNTRUSTED);
  }

  /**
   * Accepts all structurally valid estimates with fixed standard deviations.
   *
   * @param xyStdDevMeters Fixed XY standard deviation in meters.
   * @param thetaStdDevRadians Fixed heading standard deviation in radians.
   * @return Unfiltered configuration.
   */
  public static PoseEstimateConfig noFiltering(double xyStdDevMeters, double thetaStdDevRadians) {
    return new PoseEstimateConfig()
        .withStdDevXY(xyStdDevMeters)
        .withStdDevTheta(thetaStdDevRadians)
        .withStdDevDistanceScaling(0)
        .withStdDevTagCountDivision(0);
  }

  private double xyStdDev = 0.3;
  private double thetaStdDev = UNTRUSTED;
  private double distanceExponent = 1.0;
  private double minScalingDistance = 0.0;
  private double maxScalingDistance = Double.MAX_VALUE;
  private double tagCountExponent = 0.5;
  private double minXYStdDev = MIN_XY_STD_DEV;
  private double maxXYStdDev = UNTRUSTED;
  private double minThetaStdDev = MIN_THETA_STD_DEV;
  private double maxThetaStdDev = UNTRUSTED;

  /**
   * Sets base XY standard deviation in meters.
   *
   * @param baseMeters Base XY standard deviation in meters.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withStdDevXY(double baseMeters) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.xyStdDev = Math.clamp(baseMeters, MIN_XY_STD_DEV, UNTRUSTED);
    return copy;
  }

  /**
   * Sets base XY standard deviation clamped to [minMeters, maxMeters].
   *
   * @param baseMeters Base XY standard deviation in meters.
   * @param minMeters Minimum clamped XY standard deviation in meters.
   * @param maxMeters Maximum clamped XY standard deviation in meters.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withStdDevXY(double baseMeters, double minMeters, double maxMeters) {
    PoseEstimateConfig copy = withStdDevXY(baseMeters);
    double lo = Math.clamp(minMeters, MIN_XY_STD_DEV, UNTRUSTED);
    double hi = Math.clamp(maxMeters, MIN_XY_STD_DEV, UNTRUSTED);
    copy.minXYStdDev = Math.min(lo, hi);
    copy.maxXYStdDev = Math.max(lo, hi);
    return copy;
  }

  /**
   * Sets base heading standard deviation in radians (minimum {@link #MIN_THETA_STD_DEV}).
   *
   * @param baseRadians Base heading standard deviation in radians.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withStdDevTheta(double baseRadians) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.thetaStdDev = Math.clamp(baseRadians, MIN_THETA_STD_DEV, UNTRUSTED);
    return copy;
  }

  /**
   * Sets base heading standard deviation clamped to [minRadians, maxRadians].
   *
   * @param baseRadians Base heading standard deviation in radians.
   * @param minRadians Minimum clamped heading standard deviation in radians.
   * @param maxRadians Maximum clamped heading standard deviation in radians.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withStdDevTheta(
      double baseRadians, double minRadians, double maxRadians) {
    PoseEstimateConfig copy = withStdDevTheta(baseRadians);
    double lo = Math.clamp(minRadians, MIN_THETA_STD_DEV, UNTRUSTED);
    double hi = Math.clamp(maxRadians, MIN_THETA_STD_DEV, UNTRUSTED);
    copy.minThetaStdDev = Math.min(lo, hi);
    copy.maxThetaStdDev = Math.max(lo, hi);
    return copy;
  }

  /**
   * Scales standard deviations by avgTagDistance^exponent (0 disables).
   *
   * @param exponent Distance scaling exponent.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withStdDevDistanceScaling(double exponent) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.distanceExponent = Math.clamp(exponent, 0.0, 10.0);
    return copy;
  }

  /**
   * Scales standard deviations by clamped avgTagDistance^exponent.
   *
   * @param exponent Distance scaling exponent.
   * @param minMeters Minimum clamped distance in meters.
   * @param maxMeters Maximum clamped distance in meters.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withStdDevDistanceScaling(
      double exponent, double minMeters, double maxMeters) {
    PoseEstimateConfig copy = withStdDevDistanceScaling(exponent);
    double lo = Math.clamp(minMeters, 0.0, Double.MAX_VALUE);
    double hi = Math.clamp(maxMeters, 0.0, Double.MAX_VALUE);
    copy.minScalingDistance = Math.min(lo, hi);
    copy.maxScalingDistance = Math.max(lo, hi);
    return copy;
  }

  /**
   * Divides standard deviations by fieldedTagCount^exponent (default 0.5).
   *
   * @param exponent Tag-count divisor exponent.
   * @return Modified copy for chaining.
   */
  public PoseEstimateConfig withStdDevTagCountDivision(double exponent) {
    PoseEstimateConfig copy = new PoseEstimateConfig(this);
    copy.tagCountExponent = Math.clamp(exponent, 0.0, 10.0);
    return copy;
  }

  private Vector<N3> compute(PoseEstimate.Builder estimate) {
    double scale = 1.0;
    if (distanceExponent != 0) {
      if (!Double.isFinite(estimate.avgTagDistanceMeters) || estimate.avgTagDistanceMeters <= 0) {
        return VecBuilder.fill(UNTRUSTED, UNTRUSTED, UNTRUSTED);
      }
      double distance =
          Math.clamp(estimate.avgTagDistanceMeters, minScalingDistance, maxScalingDistance);
      scale *= Math.pow(distance, distanceExponent);
    }
    if (tagCountExponent != 0 && estimate.fieldedTagCount > 1) {
      scale /= Math.pow(estimate.fieldedTagCount, tagCountExponent);
    }
    double xy = Math.clamp(xyStdDev * scale, minXYStdDev, maxXYStdDev);
    double theta =
        thetaStdDev >= UNTRUSTED
            ? UNTRUSTED
            : Math.clamp(thetaStdDev * scale, minThetaStdDev, maxThetaStdDev);
    return VecBuilder.fill(xy, xy, theta);
  }
}
