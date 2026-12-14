// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import static org.junit.jupiter.api.Assertions.assertAll;
import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Translation3d;

class LimelightPoseEstimateTest {
  private static final double EPSILON = 1e-9;
  private static final AtomicInteger CAMERA_NUMBER = new AtomicInteger();

  @Test
  void poseUsesFieldedTagsForValidityScalingAndTimestamp() {
    LimelightResults.Builder b =
        resultsBuilder(
            new double[] {1.5, 2.5, 0.2, 0, 0, 30},
            fiducial(7, true, 0.1),
            fiducial(8, false, 0.9));
    b.frameIndex = 314;
    b.reportedTagCount = 99;
    b.stdDevsMT2 = new double[] {1, 2, 3, 4, 5, 6};
    LimelightResults results = b.build();

    try (Limelight limelight = camera()) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertTrue(estimate.isValid()),
          () -> assertTrue(estimate.isMT2()),
          () -> assertEquals(314, estimate.frameIndex),
          () -> assertEquals(99, estimate.reportedTagCount),
          () -> assertEquals(1, estimate.fieldedTagCount),
          () -> assertEquals(1.5, estimate.pose.getX(), EPSILON),
          () -> assertEquals(2.5, estimate.pose.getY(), EPSILON),
          () -> assertEquals(30, estimate.pose.getRotation().getDegrees(), EPSILON),
          () -> assertEquals(99.98, estimate.timestampSeconds, EPSILON),
          () -> assertEquals(1.2, estimate.stdDevs.get(0), EPSILON),
          () -> assertEquals(1.2, estimate.stdDevs.get(1), EPSILON),
          () -> assertArrayEquals(results.stdDevsMT2, estimate.reportedStdDevs),
          () -> assertEquals(1, estimate.getFieldedFiducials().length),
          () -> assertEquals(7, estimate.getFieldedFiducials()[0].fiducialId));
    }
  }

  @Test
  void standardDeviationScalingUsesOnlyFieldedTagCount() {
    LimelightResults oneFielded =
        results(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1), fiducial(2, false, 0.1));
    LimelightResults twoFielded =
        results(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1), fiducial(2, true, 0.1));

    try (Limelight limelight = camera()) {
      PoseEstimate one = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, oneFielded);
      PoseEstimate two = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, twoFielded);

      assertAll(
          () -> assertEquals(1.2, one.stdDevs.get(0), EPSILON),
          () -> assertEquals(1.2 / Math.sqrt(2), two.stdDevs.get(0), EPSILON));
    }
  }

  @Test
  void visibleButUnfieldedTagsUseTheDedicatedRejection() {
    LimelightResults.Builder b =
        resultsBuilder(
            new double[] {1, 2, 0, 0, 0, 10}, fiducial(1, false, 0.2), fiducial(2, false, 0.3));
    b.avgTagDistanceMeters = 0;
    LimelightResults results = b.build();

    try (Limelight limelight = camera()) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertFalse(estimate.isValid()),
          () -> assertEquals(0, estimate.fieldedTagCount),
          () -> assertTrue(has(estimate, PoseEstimateConfig.REJECT_NO_FIELDED_TAGS)),
          () -> assertTrue(has(estimate, PoseEstimateConfig.REJECT_TAG_COUNT)),
          () -> assertFalse(has(estimate, PoseEstimateConfig.REJECT_BAD_METADATA)));
    }
  }

  @Test
  void defaultMt1AmbiguityAndDistanceGatesAreSingleTagOnly() {
    LimelightResults oneTag = results(new double[] {1, 2, 0, 0, 0, 10}, fiducial(1, true, 0.8));
    LimelightResults twoTags =
        results(new double[] {1, 2, 0, 0, 0, 10}, fiducial(1, true, 0.8), fiducial(2, true, 0.9));

    try (Limelight limelight = camera()) {
      PoseEstimate one = limelight.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE, oneTag);
      PoseEstimate two = limelight.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE, twoTags);

      assertAll(
          () -> assertTrue(has(one, PoseEstimateConfig.REJECT_AMBIGUITY)),
          () -> assertTrue(has(one, PoseEstimateConfig.REJECT_TAG_DISTANCE)),
          () -> assertFalse(has(two, PoseEstimateConfig.REJECT_AMBIGUITY)),
          () -> assertFalse(has(two, PoseEstimateConfig.REJECT_TAG_DISTANCE)),
          () -> assertTrue(two.isValid()));
    }
  }

  @Test
  void configuredRejectionReasonsAccumulate() {
    PoseEstimateConfig config =
        new PoseEstimateConfig()
            .withMinTagCount(2)
            .withMaxSingleTagAmbiguity(0.5)
            .withMaxAvgTagDistance(3.0)
            .withMinAvgTagArea(1.0)
            .withFieldBounds(17.0, 8.0)
            .withFieldBoundsMargin(0);
    LimelightResults.Builder b =
        resultsBuilder(new double[] {18, 9, 0, 0, 0, 0}, fiducial(1, true, 0.8));
    b.avgTagAreaPercent = 0.5;
    LimelightResults results = b.build();

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(config)) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      int expected =
          PoseEstimateConfig.REJECT_TAG_COUNT
              | PoseEstimateConfig.REJECT_AMBIGUITY
              | PoseEstimateConfig.REJECT_TAG_DISTANCE
              | PoseEstimateConfig.REJECT_TAG_AREA
              | PoseEstimateConfig.REJECT_FIELD_BOUNDS;
      assertAll(
          () -> assertEquals(expected, estimate.rejectionFlags),
          () ->
              assertEquals(
                  "TAG_COUNT|AMBIGUITY|TAG_DISTANCE|TAG_AREA|FIELD_BOUNDS",
                  PoseEstimateConfig.describeRejection(estimate.rejectionFlags)));
    }
  }

  @Test
  void structuralRejectionsRemainDistinct() {
    LimelightResults missingPose = results(new double[] {0, 0, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    LimelightResults.Builder noTimestampB =
        resultsBuilder(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    noTimestampB.receiveTimestampSeconds = 0;
    LimelightResults noTimestamp = noTimestampB.build();
    LimelightResults.Builder badMetadataB =
        resultsBuilder(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    badMetadataB.avgTagDistanceMeters = 0;
    LimelightResults badMetadata = badMetadataB.build();
    LimelightResults.Builder decodeErrorB =
        resultsBuilder(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    decodeErrorB.error = "test decode error";
    LimelightResults decodeError = decodeErrorB.build();

    try (Limelight limelight = camera()) {
      assertAll(
          () ->
              assertTrue(
                  has(
                      limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, missingPose),
                      PoseEstimateConfig.REJECT_MISSING_POSE)),
          () ->
              assertTrue(
                  has(
                      limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, noTimestamp),
                      PoseEstimateConfig.REJECT_NO_TIMESTAMP)),
          () ->
              assertTrue(
                  has(
                      limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, badMetadata),
                      PoseEstimateConfig.REJECT_BAD_METADATA)),
          () ->
              assertTrue(
                  has(
                      limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, decodeError),
                      PoseEstimateConfig.REJECT_DECODE_ERROR)));
    }
  }

  @Test
  void noFilteringUsesConservativeFixedDefaults() {
    PoseEstimateConfig config = PoseEstimateConfig.noFiltering();
    LimelightResults.Builder b =
        resultsBuilder(
            new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1), fiducial(2, true, 0.1));
    b.avgTagDistanceMeters = 8;
    LimelightResults results = b.build();

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(config)) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertTrue(estimate.isValid()),
          () -> assertEquals(0.5, estimate.stdDevs.get(0), EPSILON),
          () -> assertEquals(0.5, estimate.stdDevs.get(1), EPSILON),
          () -> assertEquals(PoseEstimateConfig.UNTRUSTED, estimate.stdDevs.get(2), EPSILON));
    }
  }

  @Test
  void xyStandardDeviationUsesTheConfiguredMinimum() {
    PoseEstimateConfig config = PoseEstimateConfig.noFiltering(0.00001, 0.4);
    LimelightResults results = results(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(config)) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertTrue(estimate.isValid()),
          () -> assertEquals(0.0001, estimate.stdDevs.get(0), EPSILON),
          () -> assertEquals(0.0001, estimate.stdDevs.get(1), EPSILON),
          () -> assertEquals(0.4, estimate.stdDevs.get(2), EPSILON));
    }
  }

  @Test
  void noFilteringUsesFixedStandardDeviations() {
    PoseEstimateConfig config = PoseEstimateConfig.noFiltering(0.25, 0.4);
    LimelightResults.Builder b =
        resultsBuilder(
            new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1), fiducial(2, true, 0.1));
    b.avgTagDistanceMeters = 8;
    LimelightResults results = b.build();

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(config)) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertTrue(estimate.isValid()),
          () -> assertEquals(0.25, estimate.stdDevs.get(0), EPSILON),
          () -> assertEquals(0.25, estimate.stdDevs.get(1), EPSILON),
          () -> assertEquals(0.4, estimate.stdDevs.get(2), EPSILON));
    }
  }

  @Test
  void headingStandardDeviationFloorsAtTheMinimum() {
    PoseEstimateConfig config = PoseEstimateConfig.noFiltering(0.25, 0.001);
    LimelightResults results = results(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(config)) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertEquals(PoseEstimateConfig.MIN_THETA_STD_DEV, estimate.stdDevs.get(2), EPSILON);
    }
  }

  @Test
  void clonePreservesConfigurationValues() {
    PoseEstimateConfig copy = PoseEstimateConfig.noFiltering(0.25, 0.4).clone();
    LimelightResults results = results(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(copy)) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);
      assertTrue(estimate.isValid());
      assertEquals(0.25, estimate.stdDevs.get(0), EPSILON);
      assertEquals(0.4, estimate.stdDevs.get(2), EPSILON);
    }
  }

  @Test
  void withMethodsReturnModifiedCopiesWithoutMutatingBase() {
    PoseEstimateConfig base = PoseEstimateConfig.noFiltering(0.25, 0.4);
    PoseEstimateConfig branched = base.withStdDevXY(0.9).withStdDevTheta(0.8);
    LimelightResults results = results(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));

    try (Limelight baseCam = camera().withPoseEstimateConfigMT2(base);
        Limelight branchedCam = camera().withPoseEstimateConfigMT2(branched)) {
      PoseEstimate baseEst = baseCam.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);
      PoseEstimate branchedEst = branchedCam.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertEquals(0.25, baseEst.stdDevs.get(0), EPSILON),
          () -> assertEquals(0.4, baseEst.stdDevs.get(2), EPSILON),
          () -> assertEquals(0.9, branchedEst.stdDevs.get(0), EPSILON),
          () -> assertEquals(0.8, branchedEst.stdDevs.get(2), EPSILON));
    }
  }

  @Test
  void infiniteBoundsClamp() {
    PoseEstimateConfig config =
        new PoseEstimateConfig()
            .withMaxSingleTagAmbiguity(Double.POSITIVE_INFINITY)
            .withMinAvgTagArea(Double.POSITIVE_INFINITY)
            .withStdDevXY(Double.POSITIVE_INFINITY)
            .withStdDevTheta(Double.POSITIVE_INFINITY);
    LimelightResults results = results(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.8));

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(config)) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertFalse(has(estimate, PoseEstimateConfig.REJECT_AMBIGUITY)),
          () -> assertTrue(has(estimate, PoseEstimateConfig.REJECT_TAG_AREA)),
          () -> assertTrue(estimate.stdDevs.get(0) >= PoseEstimateConfig.UNTRUSTED),
          () -> assertTrue(estimate.stdDevs.get(1) >= PoseEstimateConfig.UNTRUSTED),
          () -> assertTrue(estimate.stdDevs.get(2) >= PoseEstimateConfig.UNTRUSTED));
    }
  }

  @Test
  void poseTypeSelectsTheMatchingArrayAndReportedStandardDeviations() {
    LimelightResults.Builder b =
        resultsBuilder(new double[] {1, 0, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    b.robotPoseMT1 = pose3d(5, 0, 0, 0, 0, 0);
    b.robotPoseMT1WpiRed = pose3d(2, 0, 0, 0, 0, 0);
    b.robotPoseMT2 = pose3d(6, 0, 0, 0, 0, 0);
    b.robotPoseMT2WpiBlue = pose3d(3, 0, 0, 0, 0, 0);
    b.robotPoseMT2WpiRed = pose3d(4, 0, 0, 0, 0, 0);
    b.stdDevsMT1 = new double[] {1, 1, 1, 1, 1, 1};
    b.stdDevsMT2 = new double[] {2, 2, 2, 2, 2, 2};
    LimelightResults results = b.build();

    try (Limelight limelight = camera()) {
      PoseEstimate mt1Blue = limelight.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE, results);
      PoseEstimate mt1Red = limelight.getPoseEstimate(PoseEstimateType.MT1_WPIRED, results);
      PoseEstimate mt1Centered = limelight.getPoseEstimate(PoseEstimateType.MT1_CENTERED, results);
      PoseEstimate mt2Blue = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);
      PoseEstimate mt2Red = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIRED, results);
      PoseEstimate mt2Centered = limelight.getPoseEstimate(PoseEstimateType.MT2_CENTERED, results);

      assertAll(
          () -> assertEquals(1, mt1Blue.pose.getX(), EPSILON),
          () -> assertEquals(2, mt1Red.pose.getX(), EPSILON),
          () -> assertEquals(5, mt1Centered.pose.getX(), EPSILON),
          () -> assertEquals(3, mt2Blue.pose.getX(), EPSILON),
          () -> assertEquals(4, mt2Red.pose.getX(), EPSILON),
          () -> assertEquals(6, mt2Centered.pose.getX(), EPSILON),
          () -> assertFalse(mt1Centered.isMT2()),
          () -> assertTrue(mt2Centered.isMT2()),
          () -> assertArrayEquals(results.stdDevsMT1, mt1Blue.reportedStdDevs),
          () -> assertArrayEquals(results.stdDevsMT1, mt1Centered.reportedStdDevs),
          () -> assertArrayEquals(results.stdDevsMT2, mt2Blue.reportedStdDevs),
          () -> assertArrayEquals(results.stdDevsMT2, mt2Centered.reportedStdDevs),
          () ->
              assertEquals(5, results.getRobotPose(PoseEstimateType.MT1_CENTERED).getX(), EPSILON),
          () ->
              assertEquals(6, results.getRobotPose(PoseEstimateType.MT2_CENTERED).getX(), EPSILON),
          () ->
              assertEquals(
                  PoseEstimateType.MT2_WPIBLUE,
                  limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, null).type));
    }
  }

  @Test
  void untrustedHeadingStaysUntrustedRegardlessOfDistanceAndTagCount() {
    LimelightResults.Builder b =
        resultsBuilder(
            new double[] {1, 2, 0, 0, 0, 0},
            fiducial(1, true, 0.1),
            fiducial(2, true, 0.1),
            fiducial(3, true, 0.1),
            fiducial(4, true, 0.1));
    b.avgTagDistanceMeters = 0.25;
    LimelightResults results = b.build();

    try (Limelight limelight = camera()) {
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      assertAll(
          () -> assertTrue(estimate.isValid()),
          () -> assertEquals(PoseEstimateConfig.UNTRUSTED, estimate.stdDevs.get(2), EPSILON));
    }
  }

  @Test
  void nanAmbiguityAreaAndNegativeLatencyAreRejected() {
    PoseEstimateConfig config = PoseEstimateConfig.defaultMT1().withMinAvgTagArea(0.5);
    LimelightResults.Builder nanAmbigB =
        resultsBuilder(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, Double.NaN));
    nanAmbigB.avgTagDistanceMeters = 2;
    LimelightResults nanAmbig = nanAmbigB.build();
    LimelightResults.Builder nanAreaB =
        resultsBuilder(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    nanAreaB.avgTagDistanceMeters = 2;
    nanAreaB.avgTagAreaPercent = Double.NaN;
    LimelightResults nanArea = nanAreaB.build();
    LimelightResults.Builder negLatencyB =
        resultsBuilder(new double[] {1, 2, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    negLatencyB.avgTagDistanceMeters = 2;
    negLatencyB.captureLatencyMillis = -5;
    LimelightResults negLatency = negLatencyB.build();

    try (Limelight limelight = camera().withPoseEstimateConfigMT1(config)) {
      PoseEstimate ambigEst = limelight.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE, nanAmbig);
      PoseEstimate areaEst = limelight.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE, nanArea);
      PoseEstimate latEst = limelight.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE, negLatency);

      assertAll(
          () -> assertTrue(has(ambigEst, PoseEstimateConfig.REJECT_AMBIGUITY)),
          () -> assertTrue(has(ambigEst, PoseEstimateConfig.REJECT_NONFINITE)),
          () -> assertTrue(has(areaEst, PoseEstimateConfig.REJECT_TAG_AREA)),
          () -> assertTrue(has(areaEst, PoseEstimateConfig.REJECT_NONFINITE)),
          () -> assertTrue(has(latEst, PoseEstimateConfig.REJECT_NO_TIMESTAMP)));
    }
  }

  @Test
  void centeredFieldBoundsCenterAroundOrigin() {
    PoseEstimateConfig config =
        new PoseEstimateConfig().withFieldBounds(16.0, 8.0).withFieldBoundsMargin(0);
    LimelightResults.Builder insideB =
        resultsBuilder(new double[] {0, 0, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    insideB.robotPoseMT2 = pose3d(-7.5, -3.5, 0, 0, 0, 0);
    LimelightResults.Builder outsideB =
        resultsBuilder(new double[] {0, 0, 0, 0, 0, 0}, fiducial(1, true, 0.1));
    outsideB.robotPoseMT2 = pose3d(8.5, 0, 0, 0, 0, 0);

    try (Limelight limelight = camera().withPoseEstimateConfigMT2(config)) {
      assertAll(
          () ->
              assertTrue(
                  limelight
                      .getPoseEstimate(PoseEstimateType.MT2_CENTERED, insideB.build())
                      .isValid()),
          () ->
              assertTrue(
                  has(
                      limelight.getPoseEstimate(PoseEstimateType.MT2_CENTERED, outsideB.build()),
                      PoseEstimateConfig.REJECT_FIELD_BOUNDS)));
    }
  }

  private static Limelight camera() {
    return new Limelight("pose-test-" + CAMERA_NUMBER.incrementAndGet());
  }

  private static LimelightResults results(double[] pose, FiducialTarget... fiducials) {
    return resultsBuilder(pose, fiducials).build();
  }

  private static Pose3d pose3d(double... p) {
    if (p == null || p.length < 6) {
      return new Pose3d();
    }
    return new Pose3d(
        new Translation3d(p[0], p[1], p[2]),
        new Rotation3d(Math.toRadians(p[3]), Math.toRadians(p[4]), Math.toRadians(p[5])));
  }

  private static LimelightResults.Builder resultsBuilder(
      double[] pose, FiducialTarget... fiducials) {
    LimelightResults.Builder results = new LimelightResults.Builder();
    results.receiveTimestampSeconds = 100;
    results.captureLatencyMillis = 5;
    results.targetingLatencyMillis = 15;
    Pose3d pose3d = pose3d(pose);
    results.robotPoseMT1WpiBlue = pose3d;
    results.robotPoseMT1WpiRed = pose3d;
    results.robotPoseMT2WpiBlue = pose3d;
    results.robotPoseMT2WpiRed = pose3d;
    results.reportedTagCount = fiducials.length;
    results.avgTagDistanceMeters = 4;
    results.avgTagAreaPercent = 2;
    results.fiducialTargets = fiducials;
    return results;
  }

  private static FiducialTarget fiducial(int id, boolean fielded, double ambiguity) {
    FiducialTarget target = new FiducialTarget();
    target.fiducialId = id;
    target.fielded = fielded;
    target.ambiguity = ambiguity;
    return target;
  }

  private static boolean has(PoseEstimate estimate, int flag) {
    return (estimate.rejectionFlags & flag) != 0;
  }
}
