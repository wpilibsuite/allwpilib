// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.vision.apriltag;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Arrays;
import java.util.Map;
import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Transform3d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.numbers.N3;

class AprilTagClusterPoseEstimatorTest {
  private static final AprilTagPoseEstimator.Config kConfig =
      new AprilTagPoseEstimator.Config(0.1651, 600, 600, 320, 240);

  // Transform from the camera to the tag poses' coordinate frame
  private static final Transform3d kCameraToOrigin =
      new Transform3d(new Translation3d(0.1, -0.05, 3), new Rotation3d(0.1, -0.2, 0.05));

  private static double[] projectCorners(Pose3d tagPose) {
    return projectCorners(tagPose, kConfig, kCameraToOrigin);
  }

  private static double[] projectCorners(
      Pose3d tagPose, AprilTagPoseEstimator.Config config, Transform3d cameraToOrigin) {
    double h = config.tagSize / 2;
    Translation3d[] offsets = {
      new Translation3d(0, -h, -h),
      new Translation3d(0, h, -h),
      new Translation3d(0, h, h),
      new Translation3d(0, -h, h)
    };
    double[] corners = new double[8];
    for (int i = 0; i < 4; i++) {
      var p = tagPose.getTranslation().plus(offsets[i].rotateBy(tagPose.getRotation()));
      var c = p.rotateBy(cameraToOrigin.getRotation()).plus(cameraToOrigin.getTranslation());
      corners[2 * i] = config.fx * c.getX() / c.getZ() + config.cx;
      corners[2 * i + 1] = config.fy * c.getY() / c.getZ() + config.cy;
    }
    return corners;
  }

  private static void assertNear(Transform3d expected, Transform3d actual) {
    assertNear(expected, actual, 1e-5, 1e-5);
  }

  private static void assertNear(
      Transform3d expected,
      Transform3d actual,
      double translationTolerance,
      double angleTolerance) {
    assertEquals(
        0, expected.getTranslation().getDistance(actual.getTranslation()), translationTolerance);
    // A rotation can come out as 2π instead of 0 depending on the quaternion's sign, so measure
    // the angle the short way round.
    double angle = Math.abs(actual.getRotation().relativeTo(expected.getRotation()).getAngle());
    assertEquals(0, Math.min(angle, 2 * Math.PI - angle), angleTolerance);
  }

  @Test
  void multiTag() {
    var tagPoses =
        Map.of(
            1, new Pose3d(0, 0, 0, new Rotation3d(0, Math.PI / 2, 0)),
            2,
                new Pose3d(
                    0.5, 0.2, 0.1, new Rotation3d(0, Math.toRadians(80), Math.toRadians(10))));

    int[] ids = {1, 2, 7};
    double[][] corners = {
      projectCorners(tagPoses.get(1)), projectCorners(tagPoses.get(2)), new double[8]
    };

    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate = estimator.estimate(ids, corners, tagPoses);

    assertNear(kCameraToOrigin, estimate.pose1);
    assertTrue(estimate.error1 < 1e-3);
  }

  @Test
  void singleTag() {
    var tagPoses = Map.of(4, new Pose3d(0.2, 0.1, 0, new Rotation3d(0, Math.PI / 2, 0)));

    int[] ids = {4};
    double[][] corners = {projectCorners(tagPoses.get(4))};

    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate = estimator.estimate(ids, corners, tagPoses);

    assertNear(kCameraToOrigin, estimate.pose1);
    assertTrue(estimate.error1 <= estimate.error2);
  }

  @Test
  void singleTagFarFromOrigin() {
    // A 20 cm upright tag far from the origin, yawed 90° so it faces +Y, with the camera 2 m in
    // front of it looking straight at it.
    var config = new AprilTagPoseEstimator.Config(0.2, 600, 600, 320, 240);
    var tagPoses = Map.of(1, new Pose3d(6.5, 1.1, 1.3, new Rotation3d(0, 0, Math.PI / 2)));
    // The camera is at (6.5, 3.1, 1.3) facing -Y. Its axes (OpenCV convention: X right, Y down,
    // Z forward) are -X, -Z and -Y in field coordinates.
    var fieldToCamera = MatBuilder.fill(N3.instance, N3.instance, -1, 0, 0, 0, 0, -1, 0, -1, 0);
    var cameraToOrigin =
        new Transform3d(new Translation3d(6.5, 1.3, 3.1), new Rotation3d(fieldToCamera));

    int[] ids = {1};
    double[][] corners = {projectCorners(tagPoses.get(1), config, cameraToOrigin)};

    var estimator = new AprilTagClusterPoseEstimator(config);
    var estimate = estimator.estimate(ids, corners, tagPoses);

    // Looking exactly straight at a tag, small tilts barely move its corners, so the solved pose
    // varies by a few millimeters between platforms even though it fits the corners almost
    // exactly. The tolerances still catch a flipped or wrong pose.
    assertNear(cameraToOrigin, estimate.pose1, 0.01, 0.01);
    assertTrue(estimate.error1 < 1e-3);
  }

  @Test
  void coplanarTagsNoisyCornersAmbiguous() {
    // Two coplanar tags 20 cm apart, seen from 5 m away at 20° off their normal with less than 0.3
    // pixels of corner noise. SQPnP alone returns only the reflected pose here, over 3 m from the
    // true one.
    var tagPoses =
        Map.of(
            1, new Pose3d(0, -0.1, 0, Rotation3d.ZERO),
            2, new Pose3d(0, 0.1, 0, Rotation3d.ZERO));
    double[][] corners = {
      {299.578, 249.591, 318.126, 249.701, 318.094, 230.196, 299.447, 230.148},
      {322.224, 250.213, 340.628, 249.780, 340.660, 229.781, 322.193, 230.373}
    };

    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate = estimator.estimate(new int[] {1, 2}, corners, tagPoses);

    assertTrue(Double.isFinite(estimate.error2));
    assertTrue(estimate.getAmbiguity() > 0.2);
    var expected =
        new Translation3d(5 * Math.cos(Math.toRadians(20)), 5 * Math.sin(Math.toRadians(20)), 0);
    assertEquals(0, expected.getDistance(estimate.pose1.inverse().getTranslation()), 1.0);
  }

  @Test
  void nearlyCoplanarTagsAmbiguousInEitherOrder() {
    // Tags that are slightly out of plane with each other are as ambiguous as coplanar ones, and
    // the result must not depend on the order of the tags.
    var tagPoses =
        Map.of(
            1, new Pose3d(0, -0.1, 0, Rotation3d.ZERO),
            2, new Pose3d(0, 0.1, 0, new Rotation3d(0, 0, Math.toRadians(0.25))));
    double[] corners1 = {299.378, 249.591, 318.126, 249.701, 318.094, 230.196, 299.447, 230.148};
    double[] corners2 = {322.224, 250.213, 340.628, 249.780, 340.660, 229.781, 322.193, 230.373};

    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate =
        estimator.estimate(new int[] {1, 2}, new double[][] {corners1, corners2}, tagPoses);
    var reversed =
        estimator.estimate(new int[] {2, 1}, new double[][] {corners2, corners1}, tagPoses);

    assertTrue(estimate.getAmbiguity() > 0.2);
    assertEquals(estimate.getAmbiguity(), reversed.getAmbiguity(), 1e-3);
    assertNear(estimate.pose1, reversed.pose1, 1e-3, 1e-3);
    assertNear(estimate.pose2, reversed.pose2, 1e-3, 1e-3);
  }

  @Test
  void nonFiniteSolveReturnsFailedEstimate() {
    // NaN image corners can't be solved, which must be reported as a failed estimate.
    var tagPoses = Map.of(1, new Pose3d(0, 0, 0, new Rotation3d(0, Math.PI / 2, 0)));
    double[] nanCorners = new double[8];
    Arrays.fill(nanCorners, Double.NaN);

    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate = estimator.estimate(new int[] {1}, new double[][] {nanCorners}, tagPoses);

    assertTrue(Double.isInfinite(estimate.error1));
    assertTrue(Double.isInfinite(estimate.error2));
  }

  @Test
  void nonFiniteTagPoseReturnsFailedEstimate() {
    // The image corners are valid, so only the known tag pose can reveal that the result isn't
    // usable.
    var goodPose = new Pose3d(0, 0, 0, new Rotation3d(0, Math.PI / 2, 0));
    var badPose = new Pose3d(Double.NaN, 0, 0, new Rotation3d(0, Math.PI / 2, 0));

    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate =
        estimator.estimate(
            new int[] {1}, new double[][] {projectCorners(goodPose)}, Map.of(1, badPose));

    assertTrue(Double.isInfinite(estimate.error1));
    assertTrue(Double.isInfinite(estimate.error2));
  }

  @Test
  void noKnownTags() {
    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate = estimator.estimate(new int[] {1}, new double[][] {new double[8]}, Map.of());

    assertTrue(Double.isInfinite(estimate.error1));
    assertTrue(Double.isInfinite(estimate.error2));
  }

  @Test
  void degenerateSolveReturnsFailedEstimate() {
    // Coincident image corners make OpenCV's SQPnP reject the input
    var tagPoses =
        Map.of(
            1, new Pose3d(0, 0, 0, new Rotation3d(0, Math.PI / 2, 0)),
            2, new Pose3d(0.5, 0, 0, new Rotation3d(0, Math.PI / 2, 0)));
    double[] point = new double[8];
    Arrays.fill(point, 100);

    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    var estimate = estimator.estimate(new int[] {1, 2}, new double[][] {point, point}, tagPoses);

    assertTrue(Double.isInfinite(estimate.error1));
    assertTrue(Double.isInfinite(estimate.error2));
  }

  @Test
  void mismatchedLengths() {
    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    assertThrows(
        IllegalArgumentException.class,
        () -> estimator.estimate(new int[] {1, 2}, new double[][] {new double[8]}, Map.of()));
  }

  @Test
  void shortCorners() {
    var estimator = new AprilTagClusterPoseEstimator(kConfig);
    assertThrows(
        IllegalArgumentException.class,
        () ->
            estimator.estimate(
                new int[] {1}, new double[][] {new double[4]}, Map.of(1, Pose3d.ZERO)));
  }
}
