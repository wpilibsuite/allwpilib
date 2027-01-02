// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.test;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.lang.management.ManagementFactory;
import java.lang.ref.Reference;
import java.lang.ref.WeakReference;
import java.util.concurrent.TimeUnit;
import javax.management.JMException;
import javax.management.ObjectName;

/** Reachability checks for tests of weak bindings. */
public final class GcAssertions {
  private static final int BLOCK_SIZE = 128 * 1024;

  private GcAssertions() {}

  /**
   * Checks that the referent survives a garbage collection.
   *
   * @param reference a weak reference to the object expected to stay live
   */
  public static void assertRetained(WeakReference<?> reference) {
    // A skipped GC request must not make a retention check pass.
    assertCollected(new WeakReference<>(new Object()));
    assertFalse(reference.refersTo(null), "Expected the referent to remain live");
  }

  /**
   * Checks that the collector can reclaim the referent.
   *
   * @param reference a weak reference to the object expected to be collectible
   */
  public static void assertCollected(WeakReference<?> reference) {
    // A VM may ignore a request or finish it asynchronously. Keep a bounded
    // set of allocations live and wait for the actual reference to clear.
    int blocks = Math.clamp(Runtime.getRuntime().maxMemory() / 8 / BLOCK_SIZE, 1, 256);
    var pressure = new byte[blocks][];
    long start = System.nanoTime();
    do {
      requestCollection();
      if (reference.refersTo(null)) {
        break;
      }
      assertTrue(
          System.nanoTime() - start < TimeUnit.SECONDS.toNanos(30),
          "Expected the referent to be collected");
      for (int i = 0; i < blocks && !reference.refersTo(null); i++) {
        pressure[i] = new byte[BLOCK_SIZE];
      }
    } while (!reference.refersTo(null));
    Reference.reachabilityFence(pressure);
  }

  @SuppressWarnings("PMD.DoNotCallGarbageCollectionExplicitly")
  private static void requestCollection() {
    // Request a whole-heap collection via HotSpot's GC.run when available.
    // System.gc() can be disabled, and a young GC may miss a tenured referent.
    try {
      var server = ManagementFactory.getPlatformMBeanServer();
      var commands = new ObjectName("com.sun.management:type=DiagnosticCommand");
      if (server.isRegistered(commands)) {
        server.invoke(commands, "gcRun", null, null);
      } else {
        System.gc();
      }
    } catch (JMException ex) {
      throw new AssertionError("Could not request garbage collection", ex);
    }
  }
}
