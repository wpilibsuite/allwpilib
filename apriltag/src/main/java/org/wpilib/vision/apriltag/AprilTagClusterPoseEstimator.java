// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.vision.apriltag;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import org.opencv.calib3d.Calib3d;
import org.opencv.core.CvType;
import org.opencv.core.Mat;
import org.opencv.core.MatOfDouble;
import org.opencv.core.MatOfPoint2f;
import org.opencv.core.MatOfPoint3f;
import org.opencv.core.Point;
import org.opencv.core.Point3;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Transform3d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.numbers.N3;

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
   * <p>Detections whose IDs are not in tagPoses are ignored. If only one tag is used, IPPE is used
   * to solve for the pose; otherwise, SQPnP is used.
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
   * <p>Tags whose IDs are not in tagPoses are ignored. If only one tag is used, IPPE is used to
   * solve for the pose; otherwise, SQPnP is used.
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

    Config config = getConfig();

    double h = config.tagSize / 2;
    Translation3d[] cornerOffsets = {
      new Translation3d(0, -h, -h),
      new Translation3d(0, h, -h),
      new Translation3d(0, h, h),
      new Translation3d(0, -h, h)
    };

    List<Point3> objectPoints = new ArrayList<>();
    List<Point> imagePoints = new ArrayList<>();
    for (int k = 0; k < ids.length; k++) {
      Pose3d tagPose = tagPoses.get(ids[k]);
      if (tagPose == null) {
        continue;
      }
      double[] c = corners[k];
      if (c == null || c.length < 8) {
        throw new IllegalArgumentException("corners[" + k + "] must have 8 values");
      }
      for (int i = 0; i < 4; i++) {
        Translation3d p =
            tagPose.getTranslation().plus(cornerOffsets[i].rotateBy(tagPose.getRotation()));
        objectPoints.add(new Point3(p.getX(), p.getY(), p.getZ()));
        imagePoints.add(new Point(c[2 * i], c[2 * i + 1]));
      }
    }
    if (objectPoints.isEmpty()) {
      return failedEstimate();
    }

    MatOfPoint3f objectMat = new MatOfPoint3f();
    MatOfPoint2f imageMat = new MatOfPoint2f();
    Mat cameraMatrix = new Mat(3, 3, CvType.CV_64F);
    MatOfDouble distCoeffs = new MatOfDouble();
    List<Mat> rvecs = new ArrayList<>();
    List<Mat> tvecs = new ArrayList<>();
    Mat reprojectionError = new Mat();
    try {
      objectMat.fromList(objectPoints);
      imageMat.fromList(imagePoints);
      cameraMatrix.put(0, 0, config.fx, 0, config.cx, 0, config.fy, config.cy, 0, 0, 1);

      int method = objectPoints.size() == 4 ? Calib3d.SOLVEPNP_IPPE : Calib3d.SOLVEPNP_SQPNP;
      int solutions =
          Calib3d.solvePnPGeneric(
              objectMat,
              imageMat,
              cameraMatrix,
              distCoeffs,
              rvecs,
              tvecs,
              false,
              method,
              new Mat(),
              new Mat(),
              reprojectionError);
      if (solutions < 1) {
        return failedEstimate();
      }

      double[] errors = new double[(int) reprojectionError.total()];
      Mat errors64 = new Mat();
      reprojectionError.convertTo(errors64, CvType.CV_64F);
      errors64.get(0, 0, errors);
      errors64.release();

      Transform3d pose1 = transformFromPnP(rvecs.get(0), tvecs.get(0));
      double error1 = errors.length > 0 ? errors[0] : 0;
      if (solutions < 2) {
        return new AprilTagPoseEstimate(pose1, Transform3d.ZERO, error1, Double.POSITIVE_INFINITY);
      }
      Transform3d pose2 = transformFromPnP(rvecs.get(1), tvecs.get(1));
      double error2 = errors.length > 1 ? errors[1] : 0;
      return new AprilTagPoseEstimate(pose1, pose2, error1, error2);
    } finally {
      objectMat.release();
      imageMat.release();
      cameraMatrix.release();
      distCoeffs.release();
      rvecs.forEach(Mat::release);
      tvecs.forEach(Mat::release);
      reprojectionError.release();
    }
  }

  private static AprilTagPoseEstimate failedEstimate() {
    return new AprilTagPoseEstimate(
        Transform3d.ZERO, Transform3d.ZERO, Double.POSITIVE_INFINITY, Double.POSITIVE_INFINITY);
  }

  private static Transform3d transformFromPnP(Mat rvec, Mat tvec) {
    Mat rmat = new Mat();
    Mat rmat64 = new Mat();
    Mat tvec64 = new Mat();
    double[] r = new double[9];
    double[] t = new double[3];
    try {
      Calib3d.Rodrigues(rvec, rmat);
      rmat.convertTo(rmat64, CvType.CV_64F);
      tvec.convertTo(tvec64, CvType.CV_64F);
      rmat64.get(0, 0, r);
      tvec64.get(0, 0, t);
    } finally {
      rmat.release();
      rmat64.release();
      tvec64.release();
    }

    Matrix<N3, N3> rotation = MatBuilder.fill(N3.instance, N3.instance, r);
    return new Transform3d(new Translation3d(t[0], t[1], t[2]), new Rotation3d(rotation));
  }
}
