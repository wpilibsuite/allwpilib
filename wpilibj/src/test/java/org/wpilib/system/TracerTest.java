// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.system;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotSame;
import static org.junit.jupiter.api.Assertions.assertSame;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.junit.jupiter.api.Assertions.fail;

import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.simulation.SimHooks;

@ResourceLock("timing")
class TracerTest {
  @BeforeEach
  void setup() {
    HAL.initialize();
    SimHooks.pauseTiming();
    SimHooks.stepTiming(1.1);
  }

  @AfterEach
  void cleanup() {
    SimHooks.resumeTiming();
  }

  private static String expected(String name, double seconds) {
    return String.format("\t%s: %.6fs", name, seconds) + "\n";
  }

  @Test
  void consumerIsSynchronousAndSharesRateLimit() throws Exception {
    var caller = Thread.currentThread();
    var reports = new LinkedBlockingQueue<String>();
    var tracer = new Tracer(reports::add);
    var calls = new AtomicInteger();
    SimHooks.stepTiming(0.25);
    tracer.addEpoch("work");
    tracer.printEpochs(
        message -> {
          assertSame(caller, Thread.currentThread());
          assertEquals(expected("work", 0.25), message);
          calls.incrementAndGet();
        });
    assertEquals(1, calls.get());

    SimHooks.stepTiming(1.0);
    tracer.printEpochs();
    tracer.clearEpochs();
    SimHooks.stepTiming(0.125);
    tracer.addEpoch("next");
    tracer.printEpochs();
    tracer.printEpochs(message -> fail("Already queued a report at this time"));
    assertEquals(expected("next", 0.125), reports.poll(5, TimeUnit.SECONDS));

    tracer.clearEpochs();
    SimHooks.stepTiming(1.1);
    tracer.printEpochs(message -> fail("Empty report"));
  }

  // Occupy the sole worker so the test controls when it can process the next snapshot.
  private static void blockReporter(CountDownLatch release)
      throws InterruptedException, ExecutionException, TimeoutException {
    var caller = Thread.currentThread();
    var started = new CompletableFuture<Thread>();
    var blocker =
        new Tracer(
            message -> {
              started.complete(Thread.currentThread());
              if (!Thread.currentThread().equals(caller)) {
                try {
                  release.await();
                } catch (InterruptedException ex) {
                  Thread.currentThread().interrupt();
                }
              }
            });
    blocker.addEpoch("blocker");
    blocker.printEpochs();
    var worker = started.get(5, TimeUnit.SECONDS);
    assertNotSame(caller, worker);
    assertTrue(worker.isDaemon());
  }

  @Test
  void queuedReportSurvivesTracerReuse() throws Exception {
    var release = new CountDownLatch(1);
    var reports = new LinkedBlockingQueue<String>();
    try {
      blockReporter(release);
      var tracer = new Tracer(reports::add);
      SimHooks.stepTiming(0.125);
      tracer.addEpoch("work");
      tracer.printEpochs();
      tracer.clearEpochs();
      SimHooks.stepTiming(1.25);
      tracer.addEpoch("work");
      tracer.printEpochs();
      tracer.clearEpochs();
      assertTrue(reports.isEmpty());
    } finally {
      release.countDown();
    }

    assertEquals(expected("work", 0.125), reports.poll(5, TimeUnit.SECONDS));
    assertEquals(expected("work", 1.25), reports.poll(5, TimeUnit.SECONDS));
  }

  @Test
  void fullQueueDropsNewReportWithoutBlockingCaller() throws Exception {
    var release = new CountDownLatch(1);
    var delivered = new CountDownLatch(Tracer.MAX_PENDING_REPORTS);
    var overflow = new CompletableFuture<String>();
    try {
      blockReporter(release);
      for (int i = 0; i < Tracer.MAX_PENDING_REPORTS; ++i) {
        var tracer = new Tracer(message -> delivered.countDown());
        tracer.addEpoch("pending");
        tracer.printEpochs();
      }
      var tracer = new Tracer(overflow::complete);
      tracer.addEpoch("overflow");
      CompletableFuture.runAsync(tracer::printEpochs).get(5, TimeUnit.SECONDS);
    } finally {
      release.countDown();
    }

    assertTrue(delivered.await(5, TimeUnit.SECONDS));
    // A later report must get through, and any queued overflow would have run before it.
    var drained = new CountDownLatch(1);
    var last = new Tracer(message -> drained.countDown());
    last.addEpoch("last");
    last.printEpochs();
    assertTrue(drained.await(5, TimeUnit.SECONDS));
    assertFalse(overflow.isDone());
  }

  @Test
  void failingReporterDoesNotStopWorker() throws Exception {
    var first = new CompletableFuture<Thread>();
    var second = new CompletableFuture<Thread>();
    var failing =
        new Tracer(
            message -> {
              first.complete(Thread.currentThread());
              throw new IllegalStateException("Test reporting failure");
            });
    failing.addEpoch("failure");
    failing.printEpochs();
    var next = new Tracer(message -> second.complete(Thread.currentThread()));
    next.addEpoch("next");
    next.printEpochs();
    assertSame(first.get(5, TimeUnit.SECONDS), second.get(5, TimeUnit.SECONDS));
  }
}
