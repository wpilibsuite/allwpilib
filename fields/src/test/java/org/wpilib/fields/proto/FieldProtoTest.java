// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields.proto;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.wpilib.math.util.UnitConversions.feetToMeters;

import java.io.IOException;
import java.util.List;
import java.util.Set;
import org.junit.jupiter.api.Test;
import org.wpilib.fields.Field;
import org.wpilib.fields.FieldCluster;
import org.wpilib.fields.FieldImage;
import org.wpilib.fields.FieldTag;
import org.wpilib.fields.FieldTarget;
import org.wpilib.fields.proto.detail.ProtobufField;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.util.protobuf.ProtobufBuffer;

class FieldProtoTest {
  private static final Field DATA =
      new Field(
          "Test Field",
          "",
          "",
          new FieldImage("frc/2026-rebuilt.png", 121, 254, 1917, 3951),
          feetToMeters(54.0),
          feetToMeters(27.0),
          "Test",
          List.of(
              new FieldTag(1, Pose3d.ZERO), new FieldTag(3, new Pose3d(0, 1, 0, Rotation3d.ZERO))));

  private static final FieldCluster CLUSTER =
      new FieldCluster(
          new Pose3d(1, 2, 3, Rotation3d.ZERO),
          List.of(
              new FieldTag(5, new Pose3d(1, 2.1, 3, Rotation3d.ZERO)),
              new FieldTag(6, new Pose3d(1, 1.9, 3, Rotation3d.ZERO))));

  private static Field makeField(List<FieldTarget> targets) {
    return new Field("Test Field", "2026", "Game", null, 16, 8, "Test", targets);
  }

  // Goes through the encoded bytes, since an in-memory message keeps state that isn't on the wire
  private static Field roundtripBytes(Field field) throws IOException {
    ProtobufField proto = Field.proto.createMessage();
    Field.proto.pack(proto, field);
    return Field.proto.unpack(ProtobufField.parseFrom(proto.toByteArray()));
  }

  @Test
  void testRoundtripClusterOnly() throws IOException {
    Field field = makeField(List.of(CLUSTER));

    Field data = roundtripBytes(field);
    assertEquals(field, data);
    assertEquals(Set.of(5, 6), data.getTargetTagPoses(5).orElseThrow().keySet());
  }

  @Test
  void testRoundtripTagsAndClusters() throws IOException {
    var tag1 = new FieldTag(1, Pose3d.ZERO);
    var tag3 = new FieldTag(3, new Pose3d(0, 1, 0, Rotation3d.ZERO));

    Field data = roundtripBytes(makeField(List.of(tag1, CLUSTER, tag3)));
    // Standalone tags come before clusters
    assertEquals(makeField(List.of(tag1, tag3, CLUSTER)), data);
  }

  @Test
  void testRoundtripNoTags() throws IOException {
    Field field = makeField(null);
    assertEquals(field, roundtripBytes(field));
  }

  @Test
  void testDuplicateTagIdFailsToDecode() {
    // A standalone tag with the same ID as a cluster member. Field's constructor rejects this, so
    // build the message by hand.
    ProtobufField proto = Field.proto.createMessage();
    Field.proto.pack(proto, makeField(List.of(CLUSTER)));
    FieldTag.proto.pack(proto.getMutableTags().next(), new FieldTag(5, Pose3d.ZERO));
    byte[] data = proto.toByteArray();

    var buffer = ProtobufBuffer.create(Field.proto);
    assertThrows(IOException.class, () -> buffer.read(data));
  }

  @Test
  void testClusterMissingPoseFailsToDecode() {
    ProtobufField proto = Field.proto.createMessage();
    Field.proto.pack(proto, makeField(List.of(CLUSTER)));
    proto.getMutableClusters().get(0).clearPose();
    byte[] data = proto.toByteArray();

    var buffer = ProtobufBuffer.create(Field.proto);
    assertThrows(IOException.class, () -> buffer.read(data));
  }

  @Test
  void testRoundtrip() {
    ProtobufField proto = Field.proto.createMessage();
    Field.proto.pack(proto, DATA);

    Field data = Field.proto.unpack(proto);
    assertEquals(DATA.getTags(), data.getTags());
    assertEquals(DATA.getFieldLength(), data.getFieldLength());
    assertEquals(DATA.getFieldWidth(), data.getFieldWidth());
  }
}
