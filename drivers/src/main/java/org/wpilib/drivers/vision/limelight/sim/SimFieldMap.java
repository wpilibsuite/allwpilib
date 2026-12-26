// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Set;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.linalg.Vector;
import org.wpilib.math.numbers.N3;
import org.wpilib.math.util.Nat;

/** A parsed .fmap file: the tags in field-center coordinates and the field size. */
final class SimFieldMap {
  private static final Set<String> MAP_KEYS = Set.of("fieldlength", "fieldwidth", "fiducials");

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
    Map<String, Object> m = Json.parseObject(contents, MAP_KEYS);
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

  // Orthonormalize 3x3 block so rounded .fmap entries pass Rotation3d checks.
  private static Matrix<N3, N3> orthonormalizeRotation(double[] t) {
    Vector<N3> x = VecBuilder.fill(t[0], t[4], t[8]);
    Vector<N3> y = VecBuilder.fill(t[1], t[5], t[9]);
    Vector<N3> z = VecBuilder.fill(t[2], t[6], t[10]);
    if (!Double.isFinite(x.norm())
        || !Double.isFinite(y.norm())
        || !Double.isFinite(z.norm())
        || x.norm() < 0.5
        || y.norm() < 0.5
        || z.norm() < 0.5) {
      throw new IllegalArgumentException("tag transform has invalid rotation matrix");
    }
    x = x.unit();
    y = y.minus(x.times(x.dot(y)));
    if (!Double.isFinite(y.norm()) || y.norm() < 0.5) {
      throw new IllegalArgumentException("tag transform has degenerate rotation matrix");
    }
    y = y.unit();
    Vector<N3> cz = Vector.cross(x, y);
    if (cz.dot(z) <= 0) {
      throw new IllegalArgumentException("tag transform rotation is not right-handed");
    }
    return MatBuilder.fill(
        Nat.N3(), Nat.N3(), x.get(0), y.get(0), cz.get(0), x.get(1), y.get(1), cz.get(1), x.get(2),
        y.get(2), cz.get(2));
  }
}
