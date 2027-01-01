// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields.proto;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.util.List;
import org.junit.jupiter.api.Test;
import org.wpilib.fields.FieldCluster;
import org.wpilib.fields.FieldTag;
import org.wpilib.fields.proto.detail.ProtobufFieldCluster;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;

class FieldClusterProtoTest {
  private static final FieldCluster DATA =
      new FieldCluster(
          new Pose3d(1, 2, 3, new Rotation3d(0, 0, Math.PI / 2)),
          List.of(
              new FieldTag(5, new Pose3d(1, 2.1, 3, Rotation3d.ZERO)),
              new FieldTag(6, new Pose3d(1, 1.9, 3, Rotation3d.ZERO))));

  @Test
  void testRoundtrip() {
    ProtobufFieldCluster proto = FieldCluster.proto.createMessage();
    FieldCluster.proto.pack(proto, DATA);

    FieldCluster data = FieldCluster.proto.unpack(proto);
    assertEquals(DATA.getPose(), data.getPose());
    assertEquals(DATA.getTags(), data.getTags());
  }
}
