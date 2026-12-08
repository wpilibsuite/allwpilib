// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

/**
 * Defines miscellaneous APIs for concurrency, data logging, lambda functions, binary serialization
 * and deserialization, native library interactions, and error reporting.
 */
open module wpilib.util {
  requires transitive us.hebi.quickbuf.runtime;
  requires transitive io.avaje.json;
  requires transitive io.avaje.jsonb;

  exports org.wpilib.util;
  exports org.wpilib.util.cleanup;
  exports org.wpilib.util.collections;
  exports org.wpilib.util.collections.prefixmap;
  exports org.wpilib.util.concurrent;
  exports org.wpilib.util.container;
  exports org.wpilib.util.function;
  exports org.wpilib.util.option;
  exports org.wpilib.util.protobuf;
  exports org.wpilib.util.runtime;
  exports org.wpilib.util.struct;
  exports org.wpilib.util.struct.parser;

  provides io.avaje.jsonb.spi.JsonbExtension with
      org.wpilib.util.jsonb.GeneratedJsonComponent;
}
