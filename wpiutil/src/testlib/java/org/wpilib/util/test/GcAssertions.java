// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util.test;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.lang.ref.Reference;
import java.lang.ref.WeakReference;
import java.util.concurrent.TimeUnit;

/** Reachability checks for tests of weak bindings. */
public final class GcAssertions {
  private GcAssertions() {}

  /**
   * Checks that the referent survives a garbage collection.
   *
   * @param reference a weak reference to the object expected to stay live
   */
  public static void assertRetained(WeakReference<?> reference) {
    collect();
    assertFalse(reference.refersTo(null), "Expected the referent to remain live");
  }

  /**
   * Checks that the collector can reclaim the referent.
   *
   * @param reference a weak reference to the object expected to be collectible
   */
  public static void assertCollected(WeakReference<?> reference) {
    // A young collection may clear the control before an older referent.
    for (int i = 0; i < 3 && !reference.refersTo(null); i++) {
      collect();
    }
    assertTrue(reference.refersTo(null), "Expected the referent to be collected");
  }

  @SuppressWarnings("PMD.DoNotCallGarbageCollectionExplicitly")
  private static void collect() {
    // System.gc() is advisory. Observe a separate weak reference so a skipped
    // request cannot make a retention check pass. Keep only a few buffers live.
    var control = new WeakReference<>(new Object());
    var pressure = new byte[8][];
    long start = System.nanoTime();
    for (int i = 0; !control.refersTo(null); i++) {
      if (i % pressure.length == 0) {
        System.gc();
      }
      assertTrue(System.nanoTime() - start < TimeUnit.SECONDS.toNanos(30), "No GC observed");
      pressure[i % pressure.length] = new byte[128 * 1024];
    }
    Reference.reachabilityFence(pressure);
  }
}
