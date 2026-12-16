// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import io.avaje.json.JsonException;
import io.avaje.json.JsonReader;
import io.avaje.jsonb.JsonType;
import io.avaje.jsonb.Jsonb;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Minimal JSON helper backed by WPILib's avaje-jsonb parser. */
final class Json {
  private static final Jsonb JSONB = Jsonb.instance();
  private static final JsonType<Object> JSON_VALUE = JSONB.type(Object.class);

  private Json() {}

  /** Parses a JSON document. Throws IllegalArgumentException on malformed input. */
  static Object parse(String text) {
    if (text == null) {
      throw new IllegalArgumentException("JSON: null input");
    }
    try {
      return JSON_VALUE.fromJson(text);
    } catch (JsonException ex) {
      throw new IllegalArgumentException("JSON: " + ex.getMessage(), ex);
    }
  }

  /** Parses a JSON object, keeping only the requested top-level keys. */
  static Map<String, Object> parseObject(String text, Set<String> keys) {
    if (text == null) {
      throw new IllegalArgumentException("JSON: null input");
    }
    try (JsonReader reader = JSONB.reader(text)) {
      reader.beginObject();
      Map<String, Object> result = new HashMap<>();
      while (reader.hasNextField()) {
        String field = reader.nextField();
        if (keys.contains(field)) {
          result.put(field, JSON_VALUE.fromJson(reader));
        } else {
          reader.skipValue();
        }
      }
      reader.endObject();
      return result;
    } catch (JsonException ex) {
      throw new IllegalArgumentException("JSON: " + ex.getMessage(), ex);
    }
  }

  /** Reads a number field from a map, or the default when missing or not a number. */
  static double number(Map<String, Object> map, String key, double fallback) {
    Object v = map.get(key);
    return v instanceof Number n ? n.doubleValue() : fallback;
  }

  /** Reads a string field from a map, or the default when missing or not a string. */
  static String string(Map<String, Object> map, String key, String fallback) {
    Object v = map.get(key);
    return v instanceof String s ? s : fallback;
  }

  /** Reads an array of numbers from a map, or an empty array. */
  static double[] numbers(Map<String, Object> map, String key) {
    Object v = map.get(key);
    if (!(v instanceof List<?> list)) {
      return new double[0];
    }
    double[] out = new double[list.size()];
    for (int i = 0; i < out.length; i++) {
      out[i] = list.get(i) instanceof Number n ? n.doubleValue() : 0.0;
    }
    return out;
  }
}
