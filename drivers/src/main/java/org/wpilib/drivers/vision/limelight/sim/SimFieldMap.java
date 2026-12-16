// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Transform3d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.numbers.N3;

/** A parsed .fmap file: the tags in field-center coordinates and the field size. */
final class SimFieldMap {
  record Tag(int id, String family, double sizeMeters, Pose3d poseFieldCenter, double[] poi) {}

  final List<Tag> tags = new ArrayList<>();
  final double fieldLengthMeters;
  final double fieldWidthMeters;

  private SimFieldMap(double fieldLengthMeters, double fieldWidthMeters) {
    this.fieldLengthMeters = fieldLengthMeters;
    this.fieldWidthMeters = fieldWidthMeters;
  }

  @SuppressWarnings("unchecked")
  static SimFieldMap parse(String contents) {
    Object root = Json.parse(contents);
    if (!(root instanceof Map<?, ?> map)) {
      throw new IllegalArgumentException("field map root must be an object");
    }
    Map<String, Object> m = (Map<String, Object>) map;
    SimFieldMap out =
        new SimFieldMap(Json.number(m, "fieldlength", 16.541), Json.number(m, "fieldwidth", 8.069));
    Object fiducials = m.get("fiducials");
    if (!(fiducials instanceof List<?> list)) {
      throw new IllegalArgumentException("field map has no fiducials array");
    }
    for (Object item : list) {
      if (!(item instanceof Map<?, ?> tagMap)) {
        continue;
      }
      Map<String, Object> t = (Map<String, Object>) tagMap;
      double[] transform = Json.numbers(t, "transform");
      if (transform.length != 16) {
        continue;
      }
      Matrix<N3, N3> rotation = orthonormalizeRotation(transform);
      Pose3d pose =
          new Pose3d(
              new Translation3d(transform[3], transform[7], transform[11]),
              new Rotation3d(rotation));
      double[] poi = Json.numbers(t, "poi");
      out.tags.add(
          new Tag(
              (int) Json.number(t, "id", -1),
              Json.string(t, "family", "apriltag3_36h11_classic"),
              Json.number(t, "size", 165.1) / 1000.0,
              pose,
              poi.length == 3 ? poi : new double[0]));
    }
    return out;
  }

  static Translation3d[] tagCorners(Tag tag, double half) {
    double[][] offsets = {{0, half, -half}, {0, -half, -half}, {0, -half, half}, {0, half, half}};
    Translation3d[] out = new Translation3d[4];
    for (int i = 0; i < 4; i++) {
      out[i] =
          tag.poseFieldCenter()
              .transformBy(
                  new Transform3d(
                      new Translation3d(offsets[i][0], offsets[i][1], offsets[i][2]),
                      new Rotation3d()))
              .getTranslation();
    }
    return out;
  }

  // Orthonormalize 3x3 block so rounded .fmap entries pass Rotation3d checks.
  private static Matrix<N3, N3> orthonormalizeRotation(double[] transform) {
    double x0 = transform[0];
    double x1 = transform[4];
    double x2 = transform[8];
    double y0 = transform[1];
    double y1 = transform[5];
    double y2 = transform[9];
    double z0 = transform[2];
    double z1 = transform[6];
    double z2 = transform[10];
    double nx = Math.sqrt(x0 * x0 + x1 * x1 + x2 * x2);
    double ny = Math.sqrt(y0 * y0 + y1 * y1 + y2 * y2);
    double nz = Math.sqrt(z0 * z0 + z1 * z1 + z2 * z2);
    if (!Double.isFinite(nx)
        || !Double.isFinite(ny)
        || !Double.isFinite(nz)
        || nx < 0.5
        || ny < 0.5
        || nz < 0.5) {
      throw new IllegalArgumentException("tag transform has invalid rotation matrix");
    }
    x0 /= nx;
    x1 /= nx;
    x2 /= nx;
    double dot = x0 * y0 + x1 * y1 + x2 * y2;
    y0 -= dot * x0;
    y1 -= dot * x1;
    y2 -= dot * x2;
    double ny2 = Math.sqrt(y0 * y0 + y1 * y1 + y2 * y2);
    if (!Double.isFinite(ny2) || ny2 < 0.5) {
      throw new IllegalArgumentException("tag transform has degenerate rotation matrix");
    }
    y0 /= ny2;
    y1 /= ny2;
    y2 /= ny2;
    double cz0 = x1 * y2 - x2 * y1;
    double cz1 = x2 * y0 - x0 * y2;
    double cz2 = x0 * y1 - x1 * y0;
    if (cz0 * z0 + cz1 * z1 + cz2 * z2 <= 0) {
      throw new IllegalArgumentException("tag transform rotation is not right-handed");
    }
    Matrix<N3, N3> rotation = new Matrix<>(N3.instance, N3.instance);
    rotation.set(0, 0, x0);
    rotation.set(1, 0, x1);
    rotation.set(2, 0, x2);
    rotation.set(0, 1, y0);
    rotation.set(1, 1, y1);
    rotation.set(2, 1, y2);
    rotation.set(0, 2, cz0);
    rotation.set(1, 2, cz1);
    rotation.set(2, 2, cz2);
    return rotation;
  }
}
