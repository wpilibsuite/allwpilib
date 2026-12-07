// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import static org.junit.jupiter.api.Assertions.assertDoesNotThrow;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.wpilib.math.util.UnitConversions.degreesToRadians;
import static org.wpilib.math.util.UnitConversions.feetToMeters;

import io.avaje.jsonb.Jsonb;
import java.util.List;
import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Transform3d;

class FieldClusterTest {
  private static final Pose3d kClusterPose =
      new Pose3d(1, 2, 0.5, new Rotation3d(0, 0, degreesToRadians(90)));

  // Offset of tag 6 from the cluster's pose.
  private static final Transform3d kTag6Offset =
      new Transform3d(0, 0.3, 0, new Rotation3d(0, 0, degreesToRadians(10)));

  // Tag poses are relative to the field.
  private static final FieldCluster kCluster =
      new FieldCluster(
          kClusterPose,
          List.of(new FieldTag(5, kClusterPose), new FieldTag(6, kClusterPose.plus(kTag6Offset))));

  private static Field makeClusterField() {
    return new Field(
        "2027 FRC Cluster Field",
        "2027",
        "Cluster Field",
        null,
        feetToMeters(54.0),
        feetToMeters(27.0),
        "frc",
        null,
        List.of(kCluster));
  }

  @Test
  void clusterTagPoses() {
    var field = makeClusterField();

    var poses = field.getClusterTagPoses(6).orElseThrow();
    assertEquals(2, poses.size());
    assertEquals(kCluster.getTags().get(0).getPose(), poses.get(5));
    assertEquals(kCluster.getTags().get(1).getPose(), poses.get(6));

    assertTrue(field.getClusterTagPoses(99).isEmpty());
  }

  @Test
  void clusterTagPosesUseOrigin() {
    var field = makeClusterField();
    field.setOrigin(Field.OriginPosition.BLUE_ALLIANCE_WALL_RIGHT_SIDE);

    var poses = field.getClusterTagPoses(5).orElseThrow();
    assertEquals(kCluster.getTags().get(0).getPose().relativeTo(field.getOrigin()), poses.get(5));
    assertEquals(kCluster.getTags().get(1).getPose().relativeTo(field.getOrigin()), poses.get(6));
  }

  @Test
  void clusterTagOffsets() {
    var field = makeClusterField();
    field.setOrigin(Field.OriginPosition.RED_ALLIANCE_WALL_RIGHT_SIDE);

    var offsets = field.getClusterTagOffsets(5).orElseThrow();
    // Offsets are relative to the cluster's pose and independent of the origin.
    assertEquals(Pose3d.ZERO, offsets.get(5));
    assertEquals(Pose3d.ZERO.plus(kTag6Offset), offsets.get(6));

    assertTrue(field.getClusterTagOffsets(99).isEmpty());
  }

  @Test
  void noClusters() {
    var field =
        new Field(
            "2027 FRC Test Field",
            "2027",
            "Test Field",
            null,
            feetToMeters(54.0),
            feetToMeters(27.0),
            "frc",
            null,
            null);

    assertTrue(field.getClusterTagPoses(1).isEmpty());
    assertTrue(field.getClusterTagOffsets(1).isEmpty());
  }

  @Test
  void deserializeMatches() {
    var field = makeClusterField();
    var fieldType = Jsonb.instance().type(Field.class);

    var deserialized = assertDoesNotThrow(() -> fieldType.fromJson(fieldType.toJson(field)));

    assertNotNull(deserialized.clusters);
    assertEquals(1, deserialized.clusters.size());
    var cluster = deserialized.clusters.get(0);
    assertEquals(kCluster.getPose(), cluster.getPose());
    assertEquals(2, cluster.getTags().size());
    for (int i = 0; i < 2; i++) {
      assertEquals(kCluster.getTags().get(i).getID(), cluster.getTags().get(i).getID());
      assertEquals(kCluster.getTags().get(i).getPose(), cluster.getTags().get(i).getPose());
    }
  }
}
