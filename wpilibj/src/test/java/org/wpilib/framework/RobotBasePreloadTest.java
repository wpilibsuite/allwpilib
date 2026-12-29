// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.framework;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.junit.jupiter.api.parallel.Resources;

class RobotBasePreloadTest {
  private static boolean s_initialized;

  private static final class Marker {
    static {
      s_initialized = true;
    }
  }

  @Test
  @ResourceLock(Resources.SYSTEM_PROPERTIES)
  void initializesClassesOnlyWhenRequested(@TempDir Path dir) throws IOException {
    Path list = dir.resolve("robotCommand.preload");
    Files.writeString(list, Marker.class.getName());
    String previous = System.clearProperty("wpilib.preloadFile");
    try {
      RobotBase.preloadClasses();
      assertFalse(s_initialized);
      System.setProperty("wpilib.preloadFile", list.toString());
      RobotBase.preloadClasses();
      assertTrue(s_initialized);
    } finally {
      if (previous == null) {
        System.clearProperty("wpilib.preloadFile");
      } else {
        System.setProperty("wpilib.preloadFile", previous);
      }
    }
  }
}
