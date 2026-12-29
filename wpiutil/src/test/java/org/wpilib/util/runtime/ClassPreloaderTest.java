// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.runtime;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.io.BufferedReader;
import java.io.StringReader;
import org.junit.jupiter.api.Test;

class ClassPreloaderTest {
  private static final class OptionalPlugin {
    static {
      loadDependency();
    }

    private static void loadDependency() {
      throw new NoClassDefFoundError("optional/Dependency");
    }
  }

  @Test
  void continuesAfterMissingClassesAndDependencies() {
    String list =
        ";comment\n\nmissing.Class\n" + OptionalPlugin.class.getName() + "\njava.lang.String\n";
    assertEquals(1, ClassPreloader.preload(new BufferedReader(new StringReader(list))));
  }
}
