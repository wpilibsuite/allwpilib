// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.vision.camera;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Arrays;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import org.junit.jupiter.api.Nested;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.condition.EnabledOnOs;
import org.junit.jupiter.api.condition.OS;

class UsbCameraTest {
  @Nested
  @EnabledOnOs(OS.LINUX)
  static class ConnectVerbose {
    @Test
    void setConnectVerboseEnabledTest() throws Exception {
      try (UsbCamera camera = new UsbCamera("Nonexistent Camera", getNonexistentCameraDev())) {
        camera.setConnectVerbose(1);

        String path = camera.getPath();
        var attempt = new CompletableFuture<String>();
        CameraServerJNI.setLogger(
            (level, file, line, message) -> {
              if (message.contains("Attempting to connect to USB camera on " + path)) {
                attempt.complete(message);
              }
            },
            20);
        assertTrue(attempt.get(30, TimeUnit.SECONDS).contains(path));
      }
    }

    @Test
    void setConnectVerboseDisabledTest() throws Exception {
      try (UsbCamera camera = new UsbCamera("Nonexistent Camera", getNonexistentCameraDev())) {
        camera.setConnectVerbose(0);
        String quiet = camera.getPath() + "-quiet";
        String verbose = camera.getPath() + "-verbose";
        var unexpected = new AtomicBoolean();
        var resumed = new CompletableFuture<Boolean>();
        CameraServerJNI.setLogger(
            (level, file, line, message) -> {
              if (message.contains("Attempting to connect to USB camera on " + quiet)) {
                unexpected.set(true);
              }
              if (message.contains("Attempting to connect to USB camera on " + verbose)) {
                resumed.complete(unexpected.get());
              }
            },
            20);

        // The camera processes path changes in order. A later verbose attempt
        // marks the end of the quiet interval in the logger's event stream.
        camera.setPath(quiet);
        camera.setPath(verbose);
        camera.setConnectVerbose(1);
        assertFalse(resumed.get(30, TimeUnit.SECONDS));
      }
    }
  }

  private static int getNonexistentCameraDev() {
    return Arrays.stream(CameraServerJNI.enumerateUsbCameras())
            .mapToInt(info -> info.dev)
            .max()
            .orElse(-1)
        + 20;
  }
}
