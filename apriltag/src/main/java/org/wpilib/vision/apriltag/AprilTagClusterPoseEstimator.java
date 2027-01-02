// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.vision.apriltag;

import java.util.Map;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Quaternion;
import org.wpilib.vision.apriltag.jni.AprilTagJNI;

/**
 * Pose estimator for clusters of AprilTag tags with known relative poses.
 *
 * <p>The corners of every detected tag with a known pose are combined into a single PnP solve,
 * which is more accurate than estimating each tag's pose individually.
 */
public class AprilTagClusterPoseEstimator extends AprilTagPoseEstimator {
  /**
   * Creates estimator.
   *
   * @param config Configuration
   */
  public AprilTagClusterPoseEstimator(Config config) {
    super(config);
  }

  /**
   * Estimates the pose of the tag poses' coordinate frame relative to the camera. This returns one
   * or two possible poses, along with the reprojection error of each.
   *
   * <p>Detections whose IDs are not in tagPoses are ignored. When the remaining tags lie in or near
   * one plane (including when there is only one), two different poses can fit their corners about
   * equally well. Both are returned, so check the estimate's ambiguity before relying on the first.
   * The second pose is omitted if only one was found.
   *
   * @param detections Tag detections
   * @param tagPoses Map of tag IDs to tag poses
   * @return Initial and (possibly) second pose estimates, or an estimate with infinite error if no
   *     detections have a known pose or the solve fails
   */
  public AprilTagPoseEstimate estimate(
      AprilTagDetection[] detections, Map<Integer, Pose3d> tagPoses) {
    int[] ids = new int[detections.length];
    double[][] corners = new double[detections.length][];
    for (int i = 0; i < detections.length; i++) {
      ids[i] = detections[i].getId();
      corners[i] = detections[i].getCorners();
    }
    return estimate(ids, corners, tagPoses);
  }

  /**
   * Estimates the pose of the tag poses' coordinate frame relative to the camera. This returns one
   * or two possible poses, along with the reprojection error of each.
   *
   * <p>Tags whose IDs are not in tagPoses are ignored. When the remaining tags lie in or near one
   * plane (including when there is only one), two different poses can fit their corners about
   * equally well. Both are returned, so check the estimate's ambiguity before relying on the first.
   * The second pose is omitted if only one was found.
   *
   * @param ids Tag IDs
   * @param corners Corner point arrays for each tag (X and Y for each corner in order)
   * @param tagPoses Map of tag IDs to tag poses
   * @return Initial and (possibly) second pose estimates, or an estimate with infinite error if no
   *     tags have a known pose or the solve fails
   * @throws IllegalArgumentException if ids and corners are not the same length, or if a used
   *     corner array has fewer than 8 values
   */
  public AprilTagPoseEstimate estimate(
      int[] ids, double[][] corners, Map<Integer, Pose3d> tagPoses) {
    if (ids.length != corners.length) {
      throw new IllegalArgumentException("ids and corners must be the same length");
    }

    // Only tags with known poses take part in the solve, so only their corners are validated and
    // passed to native code.
    int known = 0;
    for (int k = 0; k < ids.length; k++) {
      if (tagPoses.containsKey(ids[k])) {
        double[] c = corners[k];
        if (c == null || c.length < 8) {
          throw new IllegalArgumentException("corners[" + k + "] must have 8 values");
        }
        known++;
      }
    }
    int[] knownIds = new int[known];
    double[] knownCorners = new double[known * 8];
    int n = 0;
    for (int k = 0; k < ids.length; k++) {
      if (tagPoses.containsKey(ids[k])) {
        knownIds[n] = ids[k];
        System.arraycopy(corners[k], 0, knownCorners, n * 8, 8);
        n++;
      }
    }

    int[] tagIds = new int[tagPoses.size()];
    double[] poses = new double[tagPoses.size() * 7];
    int i = 0;
    for (var entry : tagPoses.entrySet()) {
      Pose3d pose = entry.getValue();
      tagIds[i] = entry.getKey();
      poses[i * 7] = pose.getX();
      poses[i * 7 + 1] = pose.getY();
      poses[i * 7 + 2] = pose.getZ();
      Quaternion q = pose.getRotation().getQuaternion();
      poses[i * 7 + 3] = q.getW();
      poses[i * 7 + 4] = q.getX();
      poses[i * 7 + 5] = q.getY();
      poses[i * 7 + 6] = q.getZ();
      i++;
    }

    Config config = getConfig();
    return AprilTagJNI.estimateClusterPose(
        knownIds,
        knownCorners,
        tagIds,
        poses,
        config.tagSize,
        config.fx,
        config.fy,
        config.cx,
        config.cy);
  }
}
