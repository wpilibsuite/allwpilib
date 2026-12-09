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

class AprilTagClusterPoseEstimatorTest {
  private static final AprilTagPoseEstimator.Config kConfig =
      new AprilTagPoseEstimator.Config(0.1651, 600, 600, 320, 240);

  // Transform from the camera to the tag poses' coordinate frame
  private static final Transform3d kCameraToOrigin =
      new Transform3d(new Translation3d(0.1, -0.05, 3), new Rotation3d(0.1, -0.2, 0.05));

  private static double[] projectCorners(Pose3d tagPose) {
    double h = kConfig.tagSize / 2;
    Translation3d[] offsets = {
      new Translation3d(0, -h, -h),
      new Translation3d(0, h, -h),
      new Translation3d(0, h, h),
      new Translation3d(0, -h, h)
    };
    double[] corners = new double[8];
    for (int i = 0; i < 4; i++) {
      var p = tagPose.getTranslation().plus(offsets[i].rotateBy(tagPose.getRotation()));
      var c = p.rotateBy(kCameraToOrigin.getRotation()).plus(kCameraToOrigin.getTranslation());
      corners[2 * i] = kConfig.fx * c.getX() / c.getZ() + kConfig.cx;
      corners[2 * i + 1] = kConfig.fy * c.getY() / c.getZ() + kConfig.cy;
    }
    return corners;
  }

  private static void assertNear(Transform3d expected, Transform3d actual) {
    assertEquals(0, expected.getTranslation().getDistance(actual.getTranslation()), 1e-5);
    assertEquals(0, actual.getRotation().relativeTo(expected.getRotation()).getAngle(), 1e-5);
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
