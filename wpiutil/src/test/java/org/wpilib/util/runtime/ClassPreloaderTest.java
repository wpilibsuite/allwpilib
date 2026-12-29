// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.runtime;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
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

class ClassPreloaderTest {
  private static final class OptionalPlugin {
    static {
      loadDependency();
    }

    private static void loadDependency() {
      throw new NoClassDefFoundError("optional/Dependency");
    }
  }

  private static final class BrokenPlugin {
    static {
      initialize();
    }

    private static void initialize() {
      throw new IllegalStateException("Initialization failed");
    }
  }

  @Test
  @ResourceLock(Resources.SYSTEM_OUT)
  void quietModeSuppressesOnlyMissingClassDiagnostics(@TempDir Path dir) throws IOException {
    Path list = dir.resolve("classes.txt");
    Files.writeString(
        list,
        ";comment\n\nmissing.Class\n" + OptionalPlugin.class.getName() + "\njava.lang.String\n");
    var output = new ByteArrayOutputStream();
    var originalOut = System.out;
    try (var capture = new PrintStream(output, true, StandardCharsets.UTF_8)) {
      System.setOut(capture);
      assertEquals(1, ClassPreloader.preloadFile(list.toString(), false));
      assertEquals(0, output.size());

      assertEquals(1, ClassPreloader.preloadFile(list.toString()));
      String messages = output.toString(StandardCharsets.UTF_8);
      assertTrue(messages.contains("Could not preload missing.Class"));
      assertTrue(messages.contains("Could not preload " + OptionalPlugin.class.getName()));

      output.reset();
      assertEquals(0, ClassPreloader.preloadFile(dir.resolve("absent.txt").toString(), false));
      assertTrue(output.toString(StandardCharsets.UTF_8).contains("Could not open preload file"));
    } finally {
      System.setOut(originalOut);
    }
  }

  @Test
  void quietModePropagatesInitializerFailures(@TempDir Path dir) throws IOException {
    Path list = dir.resolve("classes.txt");
    Files.writeString(list, BrokenPlugin.class.getName());
    assertThrows(
        ExceptionInInitializerError.class,
        () -> ClassPreloader.preloadFile(list.toString(), false));
  }
}
