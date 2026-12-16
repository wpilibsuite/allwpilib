// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import java.nio.charset.StandardCharsets;
import java.util.Arrays;

/**
 * Minimal MessagePack writer for building results envelopes. Writes the subset the camera uses:
 * maps, arrays, strings, doubles, integers, and booleans.
 */
final class MsgPackWriter {
  private byte[] buffer = new byte[4096];
  private int length;

  byte[] toByteArray() {
    return Arrays.copyOf(buffer, length);
  }

  void mapHeader(int size) {
    if (size < 16) {
      put(0x80 | size);
    } else if (size <= 0xffff) {
      put(0xde);
      put(size >>> 8);
      put(size);
    } else {
      put(0xdf);
      putInt32(size);
    }
  }

  void arrayHeader(int size) {
    if (size < 16) {
      put(0x90 | size);
    } else if (size <= 0xffff) {
      put(0xdc);
      put(size >>> 8);
      put(size);
    } else {
      put(0xdd);
      putInt32(size);
    }
  }

  void string(String value) {
    byte[] utf8 = (value == null ? "" : value).getBytes(StandardCharsets.UTF_8);
    if (utf8.length < 32) {
      put(0xa0 | utf8.length);
    } else if (utf8.length <= 0xff) {
      put(0xd9);
      put(utf8.length);
    } else if (utf8.length <= 0xffff) {
      put(0xda);
      put(utf8.length >>> 8);
      put(utf8.length);
    } else {
      put(0xdb);
      putInt32(utf8.length);
    }
    for (byte b : utf8) {
      put(b);
    }
  }

  private void putInt32(int value) {
    put(value >>> 24);
    put(value >>> 16);
    put(value >>> 8);
    put(value);
  }

  void bool(boolean value) {
    put(value ? 0xc3 : 0xc2);
  }

  void integer(long value) {
    if (value >= 0 && value <= 127) {
      put((int) value);
    } else if (value >= -32 && value < 0) {
      put((int) value);
    } else {
      put(0xd3);
      for (int shift = 56; shift >= 0; shift -= 8) {
        put((int) (value >>> shift));
      }
    }
  }

  void real(double value) {
    put(0xcb);
    long bits = Double.doubleToLongBits(value);
    for (int shift = 56; shift >= 0; shift -= 8) {
      put((int) (bits >>> shift));
    }
  }

  void doubles(double[] values) {
    arrayHeader(values.length);
    for (double v : values) {
      real(v);
    }
  }

  void entry(String key, String value) {
    string(key);
    string(value);
  }

  void entry(String key, double value) {
    string(key);
    real(value);
  }

  void entry(String key, long value) {
    string(key);
    integer(value);
  }

  void entry(String key, boolean value) {
    string(key);
    bool(value);
  }

  void entry(String key, double[] values) {
    string(key);
    doubles(values);
  }

  private void put(int b) {
    if (length == buffer.length) {
      buffer = Arrays.copyOf(buffer, buffer.length * 2);
    }
    buffer[length++] = (byte) b;
  }
}
