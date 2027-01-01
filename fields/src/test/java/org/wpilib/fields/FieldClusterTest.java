// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertInstanceOf;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import io.avaje.json.JsonDataException;
import io.avaje.jsonb.Jsonb;
import java.util.List;
import java.util.Map;
import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Transform3d;

class FieldClusterTest {
  private static final Pose3d CLUSTER_POSE = new Pose3d(1, 2, 0, new Rotation3d(0, 0, Math.PI / 2));
  private static final Transform3d OFFSET =
      new Transform3d(0, 0.5, 0, new Rotation3d(0, 0, Math.PI / 6));

  // Cluster tag poses are field-relative, like standalone tags.
  private static final Pose3d TAG_3_POSE = CLUSTER_POSE.plus(OFFSET);

  private static Field makeField() {
    return new Field(
        "Cluster Test Field",
        "2027",
        "Test",
        null,
        16.0,
        8.0,
        "frc",
        List.of(
            new FieldTag(1, Pose3d.ZERO),
            new FieldCluster(
                CLUSTER_POSE,
                List.of(new FieldTag(2, CLUSTER_POSE), new FieldTag(3, TAG_3_POSE)))));
  }

  @Test
  void roundTripPreservesKinds() {
    var field = makeField();
    var type = Jsonb.instance().type(Field.class);

    var deserialized = type.fromJson(type.toJson(field));

    assertEquals(field, deserialized);
    assertInstanceOf(FieldTag.class, deserialized.getTargets().get(0));
    assertInstanceOf(FieldCluster.class, deserialized.getTargets().get(1));
  }

  @Test
  void legacyTagOnlyJsonStillLoads() {
    String json =
        """
        {"name":"Legacy","season":"2027","game":"Test","program":"frc",
         "field-dimensions":{"length":16.0,"width":8.0},
         "field-tags":[{"ID":7,"pose":{"translation":{"x":1.0,"y":0.0,"z":0.0},
           "rotation":{"quaternion":{"W":1.0,"X":0.0,"Y":0.0,"Z":0.0}}}}]}
        """;

    var field = Jsonb.instance().type(Field.class).fromJson(json);

    assertInstanceOf(FieldTag.class, field.getTargets().get(0));
    assertEquals(new Pose3d(1, 0, 0, Rotation3d.ZERO), field.getTagPose(7).orElseThrow());
  }

  @Test
  void clusterJsonUsesFieldRelativeTags() {
    String json =
        """
        {"name":"Cluster","season":"2027","game":"Test","program":"frc",
         "field-dimensions":{"length":16.0,"width":8.0},
         "field-tags":[{"pose":{"translation":{"x":1.0,"y":0.0,"z":0.0},
           "rotation":{"quaternion":{"W":1.0,"X":0.0,"Y":0.0,"Z":0.0}}},
          "tags":[{"ID":4,"pose":{"translation":{"x":1.0,"y":0.5,"z":0.0},
           "rotation":{"quaternion":{"W":1.0,"X":0.0,"Y":0.0,"Z":0.0}}}}]}]}
        """;

    var field = Jsonb.instance().type(Field.class).fromJson(json);

    var cluster = assertInstanceOf(FieldCluster.class, field.getTargets().get(0));
    assertEquals(
        List.of(new FieldTag(4, new Pose3d(1, 0.5, 0, Rotation3d.ZERO))), cluster.getTags());
    assertEquals(new Pose3d(1, 0.5, 0, Rotation3d.ZERO), field.getTagPose(4).orElseThrow());
  }

  private static final String POSE_JSON =
      """
      {"translation":{"x":0.0,"y":0.0,"z":0.0},
       "rotation":{"quaternion":{"W":1.0,"X":0.0,"Y":0.0,"Z":0.0}}}""";

  private static String clusterWithMembers(String members) {
    return "{\"pose\":" + POSE_JSON + ",\"tags\":[" + members + "]}";
  }

  private static String fieldWithClusterMembers(String members) {
    return "{\"name\":\"Bad\",\"season\":\"2027\",\"game\":\"Test\",\"program\":\"frc\","
        + "\"field-dimensions\":{\"length\":16.0,\"width\":8.0},"
        + "\"field-tags\":["
        + clusterWithMembers(members)
        + "]}";
  }

  @Test
  void nestedClustersAreRejected() {
    var type = Jsonb.instance().type(Field.class);
    String nested =
        fieldWithClusterMembers(
            "{\"pose\":%s,\"tags\":[{\"ID\":5,\"pose\":%s}]}".formatted(POSE_JSON, POSE_JSON));
    String ambiguous =
        fieldWithClusterMembers("{\"ID\":5,\"tags\":[],\"pose\":%s}".formatted(POSE_JSON));

    assertThrows(JsonDataException.class, () -> type.fromJson(nested));
    assertThrows(JsonDataException.class, () -> type.fromJson(ambiguous));
  }

  @Test
  void clusterMemberWithoutIdIsRejected() {
    var type = Jsonb.instance().type(Field.class);
    String json = fieldWithClusterMembers("{\"pose\":%s}".formatted(POSE_JSON));

    assertThrows(JsonDataException.class, () -> type.fromJson(json));
  }

  @Test
  void clusterRoundTripsOnItsOwn() {
    var cluster = (FieldCluster) makeField().getTargets().get(1);
    var type = Jsonb.instance().type(FieldCluster.class);

    assertEquals(cluster, type.fromJson(type.toJson(cluster)));
  }

  // Reading a FieldCluster directly applies the same member rules as loading a whole Field.
  @Test
  void malformedMembersAreRejectedWhenReadingAClusterDirectly() {
    var type = Jsonb.instance().type(FieldCluster.class);
    String nested =
        clusterWithMembers(clusterWithMembers("{\"ID\":7,\"pose\":%s}".formatted(POSE_JSON)));
    String missingId = clusterWithMembers("{\"pose\":%s}".formatted(POSE_JSON));
    String missingPose = clusterWithMembers("{\"ID\":7}");

    assertThrows(JsonDataException.class, () -> type.fromJson(nested));
    assertThrows(JsonDataException.class, () -> type.fromJson(missingId));
    assertThrows(JsonDataException.class, () -> type.fromJson(missingPose));
  }

  @Test
  void clusterWithoutPoseOrTagsIsRejected() {
    var type = Jsonb.instance().type(FieldCluster.class);
    String missingPose = "{\"tags\":[{\"ID\":7,\"pose\":%s}]}".formatted(POSE_JSON);

    assertThrows(JsonDataException.class, () -> type.fromJson(missingPose));
    assertThrows(JsonDataException.class, () -> type.fromJson("{\"pose\":" + POSE_JSON + "}"));
  }

  // The field generator applies the same rule to bundled layouts.
  @Test
  void emptyClusterIsRejected() {
    var fieldType = Jsonb.instance().type(Field.class);
    var clusterType = Jsonb.instance().type(FieldCluster.class);

    assertThrows(JsonDataException.class, () -> fieldType.fromJson(fieldWithClusterMembers("")));
    assertThrows(JsonDataException.class, () -> clusterType.fromJson(clusterWithMembers("")));
  }

  @Test
  void constructingEmptyClusterIsRejected() {
    assertThrows(IllegalArgumentException.class, () -> new FieldCluster(CLUSTER_POSE, List.of()));
  }

  private static Field fieldWithTargets(List<FieldTarget> targets) {
    return new Field("Bad", "2027", "Test", null, 16.0, 8.0, "frc", targets);
  }

  @Test
  void duplicateTagIdsAreRejected() {
    // Standalone tag and cluster member share an ID
    assertThrows(
        IllegalArgumentException.class,
        () ->
            fieldWithTargets(
                List.of(
                    new FieldTag(2, Pose3d.ZERO),
                    new FieldCluster(CLUSTER_POSE, List.of(new FieldTag(2, CLUSTER_POSE))))));
    // Two members of one cluster share an ID
    assertThrows(
        IllegalArgumentException.class,
        () ->
            fieldWithTargets(
                List.of(
                    new FieldCluster(
                        CLUSTER_POSE,
                        List.of(new FieldTag(2, CLUSTER_POSE), new FieldTag(2, TAG_3_POSE))))));
    // Two clusters share an ID
    assertThrows(
        IllegalArgumentException.class,
        () ->
            fieldWithTargets(
                List.of(
                    new FieldCluster(CLUSTER_POSE, List.of(new FieldTag(2, CLUSTER_POSE))),
                    new FieldCluster(CLUSTER_POSE, List.of(new FieldTag(2, TAG_3_POSE))))));
  }

  @Test
  void duplicateTagIdsInJsonAreRejected() {
    var type = Jsonb.instance().type(Field.class);
    String json =
        fieldWithClusterMembers(
            "{\"ID\":5,\"pose\":%s},{\"ID\":5,\"pose\":%s}".formatted(POSE_JSON, POSE_JSON));

    assertThrows(IllegalArgumentException.class, () -> type.fromJson(json));
  }

  @Test
  void clusterTagOffsetsAreRelativeToClusterPose() {
    var cluster = (FieldCluster) makeField().getTargets().get(1);

    assertEquals(Map.of(2, Transform3d.ZERO, 3, OFFSET), cluster.getTagOffsets());
  }

  @Test
  void clusterTagsAreFlattenedAndQueryable() {
    var field = makeField();

    assertEquals(TAG_3_POSE, field.getTagPose(3).orElseThrow());
    assertEquals(CLUSTER_POSE, field.getTagPose(2).orElseThrow());
    assertEquals(List.of(1, 2, 3), field.getTags().stream().map(FieldTag::getID).toList());
  }

  @Test
  void targetTagPosesRespectOrigin() {
    var field = makeField();
    var origin = new Pose3d(-8, -4, 0, Rotation3d.ZERO);
    field.setOrigin(origin);

    Map<Integer, Pose3d> poses = field.getTargetTagPoses(2).orElseThrow();

    assertEquals(2, poses.size());
    assertEquals(CLUSTER_POSE.relativeTo(origin), poses.get(2));
    assertEquals(Map.of(1, Pose3d.ZERO.relativeTo(origin)), field.getTargetTagPoses(1).get());
    assertTrue(field.getTargetTagPoses(99).isEmpty());
  }
}
