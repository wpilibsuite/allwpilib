// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.struct;

import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ConcurrentMap;

/** Caches struct type strings so telemetry hot paths don't rebuild them for every value. */
final class StructTypeStrings {
  // Keyed by type name rather than struct class because some struct classes (e.g. MatrixStruct)
  // produce a different type name per instance.
  private static final ConcurrentMap<String, String> s_typeStrings = new ConcurrentHashMap<>();

  private StructTypeStrings() {}

  static String get(String typeName) {
    String typeString = s_typeStrings.get(typeName);
    if (typeString != null) {
      return typeString;
    }
    return s_typeStrings.computeIfAbsent(typeName, name -> "struct:" + name);
  }

  static void clear() {
    s_typeStrings.clear();
  }
}
