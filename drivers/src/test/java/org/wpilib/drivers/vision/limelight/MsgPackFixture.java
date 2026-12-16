// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

final class MsgPackFixture {
  private MsgPackFixture() {}

  static byte[] encode(Object value) {
    try {
      ByteArrayOutputStream bytes = new ByteArrayOutputStream();
      write(new DataOutputStream(bytes), value);
      return bytes.toByteArray();
    } catch (IOException e) {
      throw new AssertionError(e);
    }
  }

  static Map<String, Object> map(Object... entries) {
    if ((entries.length & 1) != 0) {
      throw new IllegalArgumentException("map entries must be key/value pairs");
    }
    Map<String, Object> out = new LinkedHashMap<>();
    for (int i = 0; i < entries.length; i += 2) {
      out.put((String) entries[i], entries[i + 1]);
    }
    return out;
  }

  static List<Object> list(Object... values) {
    return Arrays.asList(values);
  }

  private static void write(DataOutputStream out, Object value) throws IOException {
    if (value == null) {
      out.writeByte(0xc0);
    } else if (value instanceof Boolean bool) {
      out.writeByte(bool ? 0xc3 : 0xc2);
    } else if (value instanceof Float || value instanceof Double) {
      out.writeByte(0xcb);
      out.writeDouble(((Number) value).doubleValue());
    } else if (value instanceof Number number) {
      writeInteger(out, number.longValue());
    } else if (value instanceof String string) {
      writeString(out, string);
    } else if (value instanceof byte[] bytes) {
      writeBinary(out, bytes);
    } else if (value instanceof double[] values) {
      writeArrayHeader(out, values.length);
      for (double item : values) {
        write(out, item);
      }
    } else if (value instanceof long[] values) {
      writeArrayHeader(out, values.length);
      for (long item : values) {
        write(out, item);
      }
    } else if (value instanceof Object[] values) {
      writeArrayHeader(out, values.length);
      for (Object item : values) {
        write(out, item);
      }
    } else if (value instanceof List<?> values) {
      writeArrayHeader(out, values.size());
      for (Object item : values) {
        write(out, item);
      }
    } else if (value instanceof Map<?, ?> values) {
      writeMapHeader(out, values.size());
      for (Map.Entry<?, ?> entry : values.entrySet()) {
        writeString(out, (String) entry.getKey());
        write(out, entry.getValue());
      }
    } else {
      throw new IllegalArgumentException("unsupported fixture type: " + value.getClass());
    }
  }

  private static void writeInteger(DataOutputStream out, long value) throws IOException {
    if (value >= 0 && value <= 127) {
      out.writeByte((int) value);
    } else if (value >= -32 && value < 0) {
      out.writeByte((int) value);
    } else {
      out.writeByte(0xd3);
      out.writeLong(value);
    }
  }

  private static void writeString(DataOutputStream out, String value) throws IOException {
    byte[] utf8 = value.getBytes(StandardCharsets.UTF_8);
    if (utf8.length < 32) {
      out.writeByte(0xa0 | utf8.length);
    } else if (utf8.length <= 0xff) {
      out.writeByte(0xd9);
      out.writeByte(utf8.length);
    } else {
      out.writeByte(0xda);
      out.writeShort(utf8.length);
    }
    out.write(utf8);
  }

  private static void writeBinary(DataOutputStream out, byte[] value) throws IOException {
    if (value.length <= 0xff) {
      out.writeByte(0xc4);
      out.writeByte(value.length);
    } else {
      out.writeByte(0xc5);
      out.writeShort(value.length);
    }
    out.write(value);
  }

  private static void writeArrayHeader(DataOutputStream out, int size) throws IOException {
    if (size < 16) {
      out.writeByte(0x90 | size);
    } else {
      out.writeByte(0xdc);
      out.writeShort(size);
    }
  }

  private static void writeMapHeader(DataOutputStream out, int size) throws IOException {
    if (size < 16) {
      out.writeByte(0x80 | size);
    } else {
      out.writeByte(0xde);
      out.writeShort(size);
    }
  }
}
