// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.File;
import java.io.IOException;
import java.net.URISyntaxException;
import java.nio.file.Path;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;
import org.junit.jupiter.api.Test;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.simulation.SystemcoreDataJNI;
import org.wpilib.util.runtime.RuntimeLoader;

class CallbackStoreTest {
  private static String classPathEntry(Class<?> cls) throws URISyntaxException {
    return Path.of(cls.getProtectionDomain().getCodeSource().getLocation().toURI()).toString();
  }

  @Test
  void concurrentCallbacksCanCloseTheSameStore()
      throws IOException, InterruptedException, URISyntaxException {
    // A monitor deadlock in native cancellation cannot be interrupted or safely
    // cleaned up in the test JVM. Gradle also uses a separate test class loader.
    var classPath =
        String.join(
            File.pathSeparator,
            classPathEntry(CallbackStoreTest.class),
            classPathEntry(CallbackStore.class),
            classPathEntry(HAL.class),
            classPathEntry(RuntimeLoader.class));
    var child =
        new ProcessBuilder(
                Path.of(System.getProperty("java.home"), "bin", "java").toString(),
                "--enable-native-access=ALL-UNNAMED",
                "-Djava.library.path=" + System.getProperty("java.library.path"),
                "-cp",
                classPath,
                CallbackStoreTest.class.getName())
            .inheritIO()
            .start();
    try {
      assertTrue(child.waitFor(60, TimeUnit.SECONDS), "Concurrent callback close deadlocked");
      assertEquals(0, child.exitValue(), "Concurrent callback close failed");
    } finally {
      child.destroyForcibly();
    }
  }

  static void main() throws InterruptedException {
    if (!HAL.initialize()) {
      throw new IllegalStateException("HAL initialization failed");
    }
    SystemcoreSim.resetData();
    var store = new AtomicReference<CallbackStore>();
    var entered = new CountDownLatch(2);
    var closed = new AtomicInteger();
    var cancellations = new AtomicInteger();
    int handle =
        SystemcoreDataJNI.registerVInVoltageCallback(
            (name, value) -> {
              // Both invocations must be active when the first close starts draining callbacks.
              entered.countDown();
              try {
                entered.await();
                store.get().close();
                closed.incrementAndGet();
              } catch (InterruptedException ex) {
                Thread.currentThread().interrupt();
              }
            },
            false);
    var callbackStore =
        new CallbackStore(
            handle,
            uid -> {
              cancellations.incrementAndGet();
              SystemcoreDataJNI.cancelVInVoltageCallback(uid);
            });
    store.set(callbackStore);

    try (callbackStore) {
      var first = Thread.ofPlatform().start(() -> SystemcoreSim.setVInVoltage(10.0));
      var second = Thread.ofPlatform().start(() -> SystemcoreSim.setVInVoltage(11.0));
      first.join();
      second.join();
    }
    SystemcoreSim.setVInVoltage(12.0);
    if (closed.get() != 2 || cancellations.get() != 1) {
      throw new AssertionError(
          "Closes: " + closed.get() + ", cancellations: " + cancellations.get());
    }
    HAL.shutdown();
  }
}
