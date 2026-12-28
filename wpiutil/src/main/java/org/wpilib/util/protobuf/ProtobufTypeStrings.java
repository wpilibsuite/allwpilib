// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.protobuf;

import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ConcurrentMap;

/** Caches protobuf type strings so telemetry hot paths don't rebuild them for every value. */
final class ProtobufTypeStrings {
  private static final ConcurrentMap<String, String> s_typeStrings = new ConcurrentHashMap<>();

  private ProtobufTypeStrings() {}

  static String get(String messageFullName) {
    String typeString = s_typeStrings.get(messageFullName);
    if (typeString != null) {
      return typeString;
    }
    return s_typeStrings.computeIfAbsent(messageFullName, name -> "proto:" + name);
  }

  static void clear() {
    s_typeStrings.clear();
  }
}
