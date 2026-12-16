// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import org.wpilib.math.geometry.Translation3d;

/**
 * Pinhole camera model with OpenCV distortion. 3D points are in the camera's right-handed NWU frame
 * (x forward, y left, z up), pixels use top-left origin (+u right, +v down), and targeting angles
 * (tx, ty) use the centered Limelight optical frame (+tx right, +ty up).
 */
final class SimCamera {
  final int width;
  final int height;
  private final double fx;
  private final double fy;
  private final double cx;
  private final double cy;
  private final double k1;
  private final double k2;
  private final double p1;
  private final double p2;
  private final double k3;
  private final double maxMonotonicR2;

  SimCamera(LimelightHardware hardware) {
    this(
        hardware.getWidthPixels(),
        hardware.getHeightPixels(),
        hardware.getCameraMatrix(),
        hardware.getDistortion());
  }

  SimCamera(int width, int height, double[] cameraMatrix, double[] distortion) {
    this.width = width;
    this.height = height;
    fx = cameraMatrix[0];
    cx = cameraMatrix[2];
    fy = cameraMatrix[4];
    cy = cameraMatrix[5];
    k1 = distortion.length > 0 ? distortion[0] : 0;
    k2 = distortion.length > 1 ? distortion[1] : 0;
    p1 = distortion.length > 2 ? distortion[2] : 0;
    p2 = distortion.length > 3 ? distortion[3] : 0;
    k3 = distortion.length > 4 ? distortion[4] : 0;
    maxMonotonicR2 = computeMaxMonotonicR2();
  }

  // Largest undistorted r^2 where radial distortion stays strictly increasing and positive.
  private double computeMaxMonotonicR2() {
    if (k1 == 0.0 && k2 == 0.0 && p1 == 0.0 && p2 == 0.0 && k3 == 0.0) {
      return Double.POSITIVE_INFINITY;
    }
    double maxR = 4.0;
    double step = 0.01;
    for (double r = step; r <= maxR; r += step) {
      double r2 = r * r;
      double r4 = r2 * r2;
      double r6 = r4 * r2;
      double radial = 1 + k1 * r2 + k2 * r4 + k3 * r6;
      double derivative = 1 + 3 * k1 * r2 + 5 * k2 * r4 + 7 * k3 * r6;
      if (radial <= 0 || derivative <= 0) {
        double safeR = r - step;
        return safeR * safeR;
      }
    }
    return maxR * maxR;
  }

  double focalLengthPixels() {
    return (fx + fy) / 2;
  }

  double hfovDegrees() {
    return Math.toDegrees(2 * Math.atan(width / (2 * fx)));
  }

  double vfovDegrees() {
    return Math.toDegrees(2 * Math.atan(height / (2 * fy)));
  }

  // Projects camera-space NWU point to pixels; returns empty if behind the image plane.
  double[] project(Translation3d pointCameraSpace) {
    double depth = pointCameraSpace.getX();
    if (depth < 1e-3) {
      return new double[0];
    }
    double a = -pointCameraSpace.getY() / depth;
    double b = -pointCameraSpace.getZ() / depth;
    double r2 = a * a + b * b;
    if (r2 > maxMonotonicR2) {
      return new double[0];
    }
    double radial = 1 + k1 * r2 + k2 * r2 * r2 + k3 * r2 * r2 * r2;
    if (radial <= 0) {
      return new double[0];
    }
    double ad = a * radial + 2 * p1 * a * b + p2 * (r2 + 2 * a * a);
    double bd = b * radial + p1 * (r2 + 2 * b * b) + 2 * p2 * a * b;
    return new double[] {fx * ad + cx, fy * bd + cy};
  }

  // Fixed-point inversion of OpenCV distortion; returns NWU ray with x = 1.
  double[] unproject(double u, double v) {
    double ad = (u - cx) / fx;
    double bd = (v - cy) / fy;
    double a = ad;
    double b = bd;
    for (int i = 0; i < 10; i++) {
      double r2 = a * a + b * b;
      double radial = 1 + k1 * r2 + k2 * r2 * r2 + k3 * r2 * r2 * r2;
      if (Math.abs(radial) < 1e-6) {
        break;
      }
      double da = 2 * p1 * a * b + p2 * (r2 + 2 * a * a);
      double db = p1 * (r2 + 2 * b * b) + 2 * p2 * a * b;
      a = (ad - da) / radial;
      b = (bd - db) / radial;
    }
    return new double[] {1, -a, -b};
  }

  double[] normalizedToPixel(double nx, double ny) {
    return new double[] {
      nx * (0.5 * width) + 0.5 * width - 0.5, -ny * (0.5 * height) + 0.5 * height - 0.5
    };
  }

  double[] pixelToDegrees(double u, double v) {
    double[] ray = unproject(u, v);
    return new double[] {Math.toDegrees(Math.atan(-ray[1])), Math.toDegrees(Math.atan(ray[2]))};
  }

  double txDegrees(Translation3d pointCameraSpace) {
    return Math.toDegrees(Math.atan2(-pointCameraSpace.getY(), pointCameraSpace.getX()));
  }

  double tyDegrees(Translation3d pointCameraSpace) {
    return Math.toDegrees(Math.atan2(pointCameraSpace.getZ(), pointCameraSpace.getX()));
  }

  boolean inside(double[] pixel) {
    return pixel[0] >= 0 && pixel[0] <= width && pixel[1] >= 0 && pixel[1] <= height;
  }

  double areaPercent(double[][] corners) {
    double sum = 0;
    for (int i = 0; i < corners.length; i++) {
      double[] p = corners[i];
      double[] q = corners[(i + 1) % corners.length];
      sum += p[0] * q[1] - q[0] * p[1];
    }
    return Math.abs(sum) / 2.0 / (width * (double) height) * 100.0;
  }
}
