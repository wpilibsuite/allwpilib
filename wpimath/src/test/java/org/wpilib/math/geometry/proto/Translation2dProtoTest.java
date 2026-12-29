// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.geometry.proto;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotSame;
import static org.junit.jupiter.api.Assertions.assertSame;

import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Translation2d;
import org.wpilib.math.geometry.proto.detail.ProtobufTranslation2d;
import org.wpilib.util.protobuf.Protobuf;

class Translation2dProtoTest {
  private static final Translation2d DATA = new Translation2d(3.504, 22.9);

  @Test
  void testRoundtrip() {
    ProtobufTranslation2d proto = Translation2d.proto.createMessage();
    Translation2d.proto.pack(proto, DATA);

    Translation2d data = Translation2d.proto.unpack(proto);
    assertEquals(DATA.getX(), data.getX());
    assertEquals(DATA.getY(), data.getY());
  }

  @Test
  void testTypeStringIsReusedAcrossCalls() {
    assertEquals("proto:wpi.proto.ProtobufTranslation2d", Translation2d.proto.getTypeString());
    assertSame(Translation2d.proto.getTypeString(), Translation2d.proto.getTypeString());
  }

  @Test
  void testClearingTypeStringCacheRebuildsTypeString() {
    String before = Translation2d.proto.getTypeString();
    Protobuf.clearTypeStringCache();
    String after = Translation2d.proto.getTypeString();

    assertEquals(before, after);
    assertNotSame(before, after);
    assertSame(after, Translation2d.proto.getTypeString());
  }
}
