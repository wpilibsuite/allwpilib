// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.framework;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.junit.jupiter.api.parallel.Resources;

class RobotBasePreloadTest {
  private static final class Marker {
    static {
      System.out.println("Marker initialized");
    }
  }

  @Test
  @ResourceLock(Resources.SYSTEM_PROPERTIES)
  @ResourceLock(Resources.SYSTEM_OUT)
  void initializesClassesOnlyWhenRequested(@TempDir Path dir) throws IOException {
    Path list = dir.resolve("robotCommand.preload");
    Files.writeString(list, "missing.Class\n" + Marker.class.getName());
    var output = new ByteArrayOutputStream();
    var originalOut = System.out;
    String previous = System.clearProperty("wpilib.preloadFile");
    try (var capture = new PrintStream(output, true, StandardCharsets.UTF_8)) {
      System.setOut(capture);
      RobotBase.preloadClasses();
      System.setProperty("wpilib.preloadFile", " ");
      RobotBase.preloadClasses();
      assertEquals(0, output.size());
      System.setProperty("wpilib.preloadFile", list.toString());
      RobotBase.preloadClasses();
    } finally {
      System.setOut(originalOut);
      if (previous == null) {
        System.clearProperty("wpilib.preloadFile");
      } else {
        System.setProperty("wpilib.preloadFile", previous);
      }
    }

    var lines = output.toString(StandardCharsets.UTF_8).lines().toList();
    assertEquals(3, lines.size());
    assertEquals("********** Preloading classes **********", lines.get(0));
    assertEquals("Marker initialized", lines.get(1));
    assertTrue(lines.get(2).contains("Finished preloading classes (1 loaded in "));
    assertTrue(lines.get(2).endsWith(" ms) **********"));
  }
}
