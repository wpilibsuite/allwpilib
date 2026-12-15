// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.struct;

import java.nio.ByteBuffer;
import org.wpilib.util.Color;

/** Serializes a {@link Color} as three doubles in red, green, blue order. */
public final class ColorStruct implements Struct<Color> {
  /** Creates a serializer for {@link Color} values. */
  public ColorStruct() {}

  @Override
  public Class<Color> getTypeClass() {
    return Color.class;
  }

  @Override
  public String getTypeName() {
    return "Color";
  }

  @Override
  public int getSize() {
    return DOUBLE_SIZE * 3;
  }

  @Override
  public String getSchema() {
    return "double red;double green;double blue";
  }

  @Override
  public Color unpack(ByteBuffer bb) {
    double red = bb.getDouble();
    double green = bb.getDouble();
    double blue = bb.getDouble();
    return new Color(red, green, blue);
  }

  @Override
  public void pack(ByteBuffer bb, Color value) {
    bb.putDouble(value.red);
    bb.putDouble(value.green);
    bb.putDouble(value.blue);
  }

  @Override
  public boolean isImmutable() {
    return true;
  }
}
