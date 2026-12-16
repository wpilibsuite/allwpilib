// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.struct;

import java.nio.ByteBuffer;
import org.wpilib.util.Color8Bit;

/** Serializes a {@link Color8Bit} as three unsigned bytes in red, green, blue order. */
public final class Color8BitStruct implements Struct<Color8Bit> {
  /** Creates a serializer for {@link Color8Bit} values. */
  public Color8BitStruct() {}

  @Override
  public Class<Color8Bit> getTypeClass() {
    return Color8Bit.class;
  }

  @Override
  public String getTypeName() {
    return "Color8Bit";
  }

  @Override
  public int getSize() {
    return INT8_SIZE * 3;
  }

  @Override
  public String getSchema() {
    return "uint8 red;uint8 green;uint8 blue";
  }

  @Override
  public Color8Bit unpack(ByteBuffer bb) {
    int red = Byte.toUnsignedInt(bb.get());
    int green = Byte.toUnsignedInt(bb.get());
    int blue = Byte.toUnsignedInt(bb.get());
    return new Color8Bit(red, green, blue);
  }

  @Override
  public void pack(ByteBuffer bb, Color8Bit value) {
    bb.put((byte) value.red);
    bb.put((byte) value.green);
    bb.put((byte) value.blue);
  }

  @Override
  public boolean isImmutable() {
    return true;
  }
}
