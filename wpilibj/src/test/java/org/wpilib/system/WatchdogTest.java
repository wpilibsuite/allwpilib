// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.system;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.junit.jupiter.api.Assertions.fail;

import java.util.List;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.HALUtil;
import org.wpilib.hardware.hal.simulation.SimulatorJNI;
import org.wpilib.simulation.SimHooks;
import org.wpilib.util.Alert;

class WatchdogTest {
  @BeforeEach
  void setup() {
    HAL.initialize();
    SimHooks.pauseTiming();
  }

  @AfterEach
  void cleanup() {
    SimHooks.resumeTiming();
  }

  /**
   * Steps the paused clock to an odd nanosecond count of at least 2^53. Seconds in a double can't
   * represent it, so it catches rounding from converting timestamps through seconds.
   */
  private static void stepToLargeClock() {
    long now = HALUtil.getMonotonicTime();
    long target = Math.max(now, 1L << 53) | 1;
    SimulatorJNI.stepTiming(target - now);
  }

  @Test
  @ResourceLock("timing")
  void largeClockTest() {
    stepToLargeClock();

    final AtomicInteger watchdogCounter = new AtomicInteger(0);

    try (Watchdog watchdog = new Watchdog(0.4, () -> watchdogCounter.addAndGet(1))) {
      watchdog.enable();
      SimulatorJNI.stepTiming(399_999_999L);
      assertEquals(0, watchdogCounter.get(), "Watchdog triggered early");
      SimulatorJNI.stepTiming(1L);
      assertEquals(1, watchdogCounter.get(), "Watchdog didn't trigger at the timeout");

      watchdogCounter.set(0);
      watchdog.setTimeout(0.4);
      SimulatorJNI.stepTiming(200_000_000L);
      assertEquals(0.2, watchdog.getTime(), 1e-10);
      SimulatorJNI.stepTiming(199_999_999L);
      assertEquals(0, watchdogCounter.get(), "Watchdog triggered early after setTimeout");
      SimulatorJNI.stepTiming(1L);
      assertEquals(
          1, watchdogCounter.get(), "Watchdog didn't trigger at the timeout after setTimeout");

      watchdog.disable();
    }
  }

  @Test
  @ResourceLock("timing")
  void enableDisableTest() {
    final AtomicInteger watchdogCounter = new AtomicInteger(0);

    try (Watchdog watchdog = new Watchdog(0.4, () -> watchdogCounter.addAndGet(1))) {
      // Run 1
      watchdog.enable();
      SimHooks.stepTiming(0.2);
      watchdog.disable();

      assertEquals(0, watchdogCounter.get(), "Watchdog triggered early");

      // Run 2
      watchdogCounter.set(0);
      watchdog.enable();
      SimHooks.stepTiming(0.4);
      watchdog.disable();

      assertEquals(
          1, watchdogCounter.get(), "Watchdog either didn't trigger or triggered more than once");

      // Run 3
      watchdogCounter.set(0);
      watchdog.enable();
      SimHooks.stepTiming(1.0);
      watchdog.disable();

      assertEquals(
          1, watchdogCounter.get(), "Watchdog either didn't trigger or triggered more than once");
    }
  }

  @Test
  @ResourceLock("timing")
  void throwingCallbackDoesNotStopSchedulerTest() throws InterruptedException {
    checkSchedulerContinuesAfter(
        () -> {
          throw new IllegalStateException("Test watchdog failure");
        });
  }

  @Test
  @ResourceLock("timing")
  void throwingExceptionMessageDoesNotStopSchedulerTest() throws InterruptedException {
    checkSchedulerContinuesAfter(
        () -> {
          throw new IllegalStateException() {
            @Override
            public String getMessage() {
              throw new IllegalStateException("Cannot format callback failure");
            }
          };
        });
  }

  private static void checkSchedulerContinuesAfter(Runnable callback) throws InterruptedException {
    var fired = new CountDownLatch(1);
    try (var first = new Watchdog(0.1, callback);
        var second = new Watchdog(0.2, fired::countDown)) {
      first.suppressTimeoutMessage(true);
      second.suppressTimeoutMessage(true);
      first.enable();
      second.enable();

      SimHooks.stepTiming(0.1);
      assertTrue(first.isExpired());
      // A synchronous step would hang if the first callback killed the scheduler.
      SimHooks.stepTimingAsync(0.1);
      assertTrue(fired.await(5, TimeUnit.SECONDS), "Second watchdog didn't trigger");
    }
    // Closing the watchdogs must leave no unacknowledged alarm.
    SimHooks.stepTiming(0);
  }

  @Test
  @ResourceLock("timing")
  void interruptedCallbackDoesNotStopSchedulerTest() throws InterruptedException {
    for (boolean shouldThrow : new boolean[] {false, true}) {
      var fired = new CountDownLatch(1);
      try (var first =
              new Watchdog(
                  0.1,
                  () -> {
                    Thread.currentThread().interrupt();
                    if (shouldThrow) {
                      throw new IllegalStateException("Interrupted watchdog failure");
                    }
                  });
          var second = new Watchdog(0.2, fired::countDown)) {
        first.suppressTimeoutMessage(true);
        second.suppressTimeoutMessage(true);
        first.enable();
        second.enable();

        SimHooks.stepTiming(0.1);
        assertTrue(first.isExpired());
        // Avoid hanging here if the interrupt stopped the shared scheduler.
        SimHooks.stepTimingAsync(0.1);
        assertTrue(fired.await(5, TimeUnit.SECONDS), "Second watchdog didn't trigger");
      }
      Watchdog.disableAll();
      // Cleanup must leave no pending alarm that blocks subsequent simulation.
      SimHooks.stepTiming(0.1);
    }
  }

  private static class BlockingReporterWatchdog extends Watchdog {
    private final CountDownLatch m_reporting = new CountDownLatch(1);
    private final CountDownLatch m_release = new CountDownLatch(1);

    BlockingReporterWatchdog(Runnable callback) {
      super(0.1, callback);
    }

    @Override
    void reportTimeout(double timeout) {
      m_reporting.countDown();
      try {
        m_release.await();
      } catch (InterruptedException ex) {
        Thread.currentThread().interrupt();
      }
    }

    void expireAndRunWhileReporting(Runnable update)
        throws InterruptedException, ExecutionException, TimeoutException {
      // Advance past the initial timeout message rate limit.
      SimHooks.stepTiming(1.1);
      enable();
      SimHooks.stepTimingAsync(0.1);
      try {
        assertTrue(m_reporting.await(5, TimeUnit.SECONDS));
        CompletableFuture.runAsync(update).get(5, TimeUnit.SECONDS);
      } finally {
        m_release.countDown();
      }
      SimHooks.stepTiming(0);
    }
  }

  @Test
  @ResourceLock("timing")
  void timeoutReportingDoesNotReactivateClearedAlertTest() throws Exception {
    try (var alert = new Alert("watchdog-test", "Periodic overrun", Alert.Level.MEDIUM);
        var watchdog = new BlockingReporterWatchdog(() -> alert.set(true))) {
      watchdog.expireAndRunWhileReporting(
          () -> {
            // OpModeRobot disables the watchdog after periodic() and clears the alert on disable.
            watchdog.disable();
            alert.set(watchdog.isExpired());
            assertTrue(alert.get());
            alert.set(false);
          });
      assertFalse(alert.get(), "A delayed callback reactivated the cleared overrun alert");
    }
  }

  @Test
  @ResourceLock("timing")
  void timeoutReportingDoesNotBlockQueueUpdatesTest() throws Exception {
    var calls = new AtomicInteger();
    try (var watchdog = new BlockingReporterWatchdog(calls::incrementAndGet)) {
      watchdog.expireAndRunWhileReporting(
          () -> {
            assertEquals(1, calls.get(), "The callback must finish before timeout reporting");
            watchdog.disable();
            assertTrue(watchdog.isExpired());
            watchdog.setTimeout(0.2);
            assertFalse(watchdog.isExpired());
          });
      assertEquals(1, calls.get());
      assertFalse(watchdog.isExpired());
      SimHooks.stepTiming(0.2);
      assertEquals(2, calls.get());
    }
  }

  @Test
  @ResourceLock("timing")
  void timeoutReportingRespectsRateLimitAndSuppressionTest() {
    var reports = new CopyOnWriteArrayList<Double>();
    var calls = new AtomicInteger();
    try (var watchdog =
        new Watchdog(0.1, calls::incrementAndGet) {
          @Override
          void reportTimeout(double timeout) {
            reports.add(timeout);
          }
        }) {
      SimHooks.stepTiming(1.1);
      watchdog.enable();
      SimHooks.stepTiming(0.1);
      watchdog.reset();
      SimHooks.stepTiming(0.1);
      watchdog.suppressTimeoutMessage(true);
      watchdog.setTimeout(1.2);
      SimHooks.stepTiming(1.2);
      watchdog.suppressTimeoutMessage(false);
      watchdog.setTimeout(1.3);
      SimHooks.stepTiming(1.3);
      assertEquals(4, calls.get());
      assertEquals(List.of(0.1, 1.3), reports);
    }
  }

  @Test
  @ResourceLock("timing")
  void throwingCallbackDoesNotSkipTimeoutReportTest() {
    var reports = new AtomicInteger();
    try (var watchdog =
        new Watchdog(
            0.1,
            () -> {
              throw new IllegalStateException("Test watchdog failure");
            }) {
          @Override
          void reportTimeout(double timeout) {
            reports.incrementAndGet();
          }
        }) {
      SimHooks.stepTiming(1.1);
      watchdog.enable();
      SimHooks.stepTiming(0.1);
      assertEquals(1, reports.get());
    }
  }

  @Test
  @ResourceLock("timing")
  void throwingReporterDoesNotSkipCallbackOrStopSchedulerTest() throws InterruptedException {
    var reports = new AtomicInteger();
    var firstFired = new AtomicBoolean();
    var secondFired = new CountDownLatch(1);
    try (var watchdog =
            new Watchdog(0.1, () -> firstFired.set(true)) {
              @Override
              void reportTimeout(double timeout) {
                reports.incrementAndGet();
                throw new IllegalStateException("Test reporting failure");
              }
            };
        var other = new Watchdog(0.2, secondFired::countDown)) {
      SimHooks.stepTiming(1.1);
      other.suppressTimeoutMessage(true);
      watchdog.enable();
      other.enable();
      SimHooks.stepTiming(0.1);
      assertTrue(firstFired.get());
      SimHooks.stepTimingAsync(0.1);
      assertTrue(secondFired.await(5, TimeUnit.SECONDS));
      assertEquals(1, reports.get());
    }
    SimHooks.stepTiming(0);
  }

  @Test
  @ResourceLock("timing")
  void disableWithPendingAlarmTest() {
    var calls = new AtomicInteger();
    try (var other = new Watchdog(1.0, () -> {});
        var watchdog = new Watchdog(0.2, calls::incrementAndGet)) {
      watchdog.suppressTimeoutMessage(true);

      // Race the scheduler for the queue lock after signaling the shared notifier.
      for (int i = 1; i <= 50; ++i) {
        other.enable();
        watchdog.enable();
        SimHooks.stepTimingAsync(0.2);
        other.disable();
        // Wait for the pending alarm without triggering a replacement alarm.
        SimHooks.stepTiming(0);
        assertEquals(i, calls.get());
      }
    }
  }

  @Test
  @ResourceLock("timing")
  void disableDuringCallbackTest() {
    var stepReturned = new CountDownLatch(1);
    var finishedBeforeReturn = new AtomicBoolean();
    try (var other = new Watchdog(1.0, () -> {});
        var watchdog =
            new Watchdog(
                0.4,
                () -> {
                  other.disable();
                  // Changing the queue must not let stepTiming finish mid-callback.
                  try {
                    finishedBeforeReturn.set(!stepReturned.await(50, TimeUnit.MILLISECONDS));
                  } catch (InterruptedException ex) {
                    Thread.currentThread().interrupt();
                  }
                })) {
      watchdog.suppressTimeoutMessage(true);
      other.enable();
      watchdog.enable();
      SimHooks.stepTiming(0.4);
      stepReturned.countDown();
      assertTrue(finishedBeforeReturn.get());
    }
  }

  @Test
  @ResourceLock("timing")
  void resetTest() {
    final AtomicInteger watchdogCounter = new AtomicInteger(0);

    try (Watchdog watchdog = new Watchdog(0.4, () -> watchdogCounter.addAndGet(1))) {
      watchdog.enable();
      SimHooks.stepTiming(0.2);
      watchdog.reset();
      SimHooks.stepTiming(0.2);
      watchdog.disable();

      assertEquals(0, watchdogCounter.get(), "Watchdog triggered early");
    }
  }

  @Test
  @ResourceLock("timing")
  void setTimeoutTest() {
    final AtomicInteger watchdogCounter = new AtomicInteger(0);

    try (Watchdog watchdog = new Watchdog(1.0, () -> watchdogCounter.addAndGet(1))) {
      watchdog.enable();
      SimHooks.stepTiming(0.2);
      watchdog.setTimeout(0.2);

      assertEquals(0.2, watchdog.getTimeout());
      assertEquals(0, watchdogCounter.get(), "Watchdog triggered early");

      SimHooks.stepTiming(0.3);
      watchdog.disable();

      assertEquals(
          1, watchdogCounter.get(), "Watchdog either didn't trigger or triggered more than once");
    }
  }

  @Test
  @ResourceLock("timing")
  void isExpiredTest() {
    try (Watchdog watchdog = new Watchdog(0.2, () -> {})) {
      assertFalse(watchdog.isExpired());
      watchdog.enable();

      assertFalse(watchdog.isExpired());
      SimHooks.stepTiming(0.3);
      assertTrue(watchdog.isExpired());

      watchdog.disable();
      assertTrue(watchdog.isExpired());

      watchdog.reset();
      assertFalse(watchdog.isExpired());
    }
  }

  @Test
  @ResourceLock("timing")
  void epochsTest() {
    final AtomicInteger watchdogCounter = new AtomicInteger(0);

    try (Watchdog watchdog = new Watchdog(0.4, () -> watchdogCounter.addAndGet(1))) {
      // Run 1
      watchdog.enable();
      watchdog.addEpoch("Epoch 1");
      SimHooks.stepTiming(0.1);
      watchdog.addEpoch("Epoch 2");
      SimHooks.stepTiming(0.1);
      watchdog.addEpoch("Epoch 3");
      watchdog.disable();

      assertEquals(0, watchdogCounter.get(), "Watchdog triggered early");

      // Run 2
      watchdog.enable();
      watchdog.addEpoch("Epoch 1");
      SimHooks.stepTiming(0.2);
      watchdog.reset();
      SimHooks.stepTiming(0.2);
      watchdog.addEpoch("Epoch 2");
      watchdog.disable();

      assertEquals(0, watchdogCounter.get(), "Watchdog triggered early");
    }
  }

  @Test
  @ResourceLock("timing")
  void identicalDeadlineDisableTest() {
    checkIdenticalDeadlines(Watchdog::disable);
  }

  @Test
  @ResourceLock("timing")
  void identicalDeadlineResetTest() {
    checkIdenticalDeadlines(Watchdog::reset);
  }

  @Test
  @ResourceLock("timing")
  void identicalDeadlineSetTimeoutTest() {
    checkIdenticalDeadlines(watchdog -> watchdog.setTimeout(0.6));
  }

  private static void checkIdenticalDeadlines(java.util.function.Consumer<Watchdog> update) {
    AtomicInteger outerCount = new AtomicInteger();
    AtomicInteger innerCount = new AtomicInteger();
    try (Watchdog outer = new Watchdog(0.4, outerCount::incrementAndGet);
        Watchdog inner = new Watchdog(0.4, innerCount::incrementAndGet)) {
      outer.enable();
      inner.enable();
      assertEquals(outer, inner); // Public equality compares deadlines, not identity.
      SimHooks.stepTiming(0.2);
      update.accept(inner);
      SimHooks.stepTiming(0.2);
      assertEquals(1, outerCount.get());
      assertEquals(0, innerCount.get());
      inner.disable();
      SimHooks.stepTiming(1.0);
      assertEquals(1, outerCount.get());
      assertEquals(0, innerCount.get());
    }
  }

  @Test
  @ResourceLock("timing")
  void multiWatchdogTest() {
    final AtomicInteger watchdogCounter1 = new AtomicInteger(0);
    final AtomicInteger watchdogCounter2 = new AtomicInteger(0);

    try (Watchdog watchdog1 = new Watchdog(0.2, () -> watchdogCounter1.addAndGet(1));
        Watchdog watchdog2 = new Watchdog(0.6, () -> watchdogCounter2.addAndGet(1))) {
      watchdog2.enable();
      SimHooks.stepTiming(0.25);
      assertEquals(0, watchdogCounter1.get(), "Watchdog triggered early");
      assertEquals(0, watchdogCounter2.get(), "Watchdog triggered early");

      // Sleep enough such that only the watchdog enabled later times out first
      watchdog1.enable();
      SimHooks.stepTiming(0.25);
      watchdog1.disable();
      watchdog2.disable();

      assertEquals(
          1, watchdogCounter1.get(), "Watchdog either didn't trigger or triggered more than once");
      assertEquals(0, watchdogCounter2.get(), "Watchdog triggered early");
    }
  }

  @Test
  @ResourceLock("timing")
  void closeWaitsForRunningCallbackTest() throws InterruptedException {
    var started = new CountDownLatch(1);
    var release = new CountDownLatch(1);
    var finished = new AtomicBoolean();
    Watchdog watchdog =
        new Watchdog(
            0.4,
            () -> {
              started.countDown();
              try {
                release.await();
                finished.set(true);
              } catch (InterruptedException ex) {
                Thread.currentThread().interrupt();
              }
            });
    Thread closer = new Thread(watchdog::close);
    try (watchdog) {
      try {
        watchdog.enable();
        SimHooks.stepTimingAsync(0.4);
        assertTrue(started.await(30, TimeUnit.SECONDS), "Watchdog didn't trigger");
        closer.start();
        // close() must contend for the monitor held by the running callback.
        long start = System.nanoTime();
        while (closer.isAlive() && closer.getState() != Thread.State.BLOCKED) {
          assertTrue(System.nanoTime() - start < TimeUnit.SECONDS.toNanos(30));
          Thread.sleep(1);
        }
        assertEquals(Thread.State.BLOCKED, closer.getState());
      } finally {
        release.countDown();
        closer.join(30000);
      }
    }
    assertFalse(closer.isAlive());
    assertTrue(finished.get());
  }

  @Test
  void closeSkipsPendingCallbackTest() {
    // The scheduler thread may have already dequeued the watchdog when close() is called
    Watchdog watchdog = new Watchdog(0.4, () -> fail("Callback ran after close()"));
    watchdog.close();
    watchdog.runCallback();
  }
}
