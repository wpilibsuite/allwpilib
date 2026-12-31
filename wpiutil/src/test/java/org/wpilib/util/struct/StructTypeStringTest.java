// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.struct;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotSame;
import static org.junit.jupiter.api.Assertions.assertSame;

import java.nio.ByteBuffer;
import org.junit.jupiter.api.Test;

class StructTypeStringTest {
  record Sample(int value) implements StructSerializable {
    static final Struct<Sample> struct = StructGenerator.genRecord(Sample.class);
  }

  @Test
  void typeStringIsReusedAcrossCalls() {
    assertEquals("struct:Sample", Sample.struct.getTypeString());
    assertSame(Sample.struct.getTypeString(), Sample.struct.getTypeString());
  }

  @Test
  void instancesOfOneClassKeepTheirOwnTypeStrings() {
    var twoByTwo = new NamedStruct("Matrix__2_2");
    var threeByOne = new NamedStruct("Matrix__3_1");

    assertEquals("struct:Matrix__2_2", twoByTwo.getTypeString());
    assertEquals("struct:Matrix__3_1", threeByOne.getTypeString());
    assertSame(twoByTwo.getTypeString(), new NamedStruct("Matrix__2_2").getTypeString());
  }

  @Test
  void clearingTheCacheRebuildsTypeStrings() {
    String before = Sample.struct.getTypeString();
    Struct.clearTypeStringCache();
    String after = Sample.struct.getTypeString();

    assertEquals(before, after);
    assertNotSame(before, after);
    assertSame(after, Sample.struct.getTypeString());
  }

  private record NamedStruct(String typeName) implements Struct<Integer> {
    @Override
    public Class<Integer> getTypeClass() {
      return Integer.class;
    }

    @Override
    public String getTypeName() {
      return typeName;
    }

    @Override
    public int getSize() {
      return Integer.BYTES;
    }

    @Override
    public String getSchema() {
      return "int32 value";
    }

    @Override
    public Integer unpack(ByteBuffer bb) {
      return bb.getInt();
    }

    @Override
    public void pack(ByteBuffer bb, Integer value) {
      bb.putInt(value);
    }
  }
}
