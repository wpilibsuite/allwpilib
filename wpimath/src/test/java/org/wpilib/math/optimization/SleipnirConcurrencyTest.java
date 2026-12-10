// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.optimization;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertInstanceOf;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicLong;
import org.junit.jupiter.api.Test;
import org.wpilib.math.autodiff.Variable;
import org.wpilib.math.autodiff.VariablePool;

class SleipnirConcurrencyTest {
  /**
   * Thread A opens a Problem, then thread B opens one, then A creates a Variable. A's Variable must
   * be registered in A's pool, so B closing its Problem must not destroy it.
   */
  @Test
  void variablesStayInOwnThreadsPool() throws InterruptedException {
    var aOpened = new CountDownLatch(1);
    var bOpened = new CountDownLatch(1);
    var aCreatedVar = new CountDownLatch(1);
    var bClosed = new CountDownLatch(1);
    var handleBefore = new AtomicLong();
    var handleAfter = new AtomicLong();
    var errors = new ConcurrentLinkedQueue<InterruptedException>();

    Thread a =
        new Thread(
            () -> {
              try (var problem = new Problem()) {
                aOpened.countDown();

                // Wait for B to make its own VariablePool
                bOpened.await();
                var v = new Variable(1.0);

                // Native handles get set to 0 on close()
                handleBefore.set(v.getHandle());
                aCreatedVar.countDown();
                bClosed.await();
                handleAfter.set(v.getHandle());
              } catch (InterruptedException e) {
                errors.add(e);
              }
            },
            "A");
    Thread b =
        new Thread(
            () -> {
              try {
                aOpened.await();
                try (var problem = new Problem()) {
                  bOpened.countDown();

                  // Close VariablePool after A has created its own variable
                  aCreatedVar.await();
                }
                bClosed.countDown();
              } catch (InterruptedException e) {
                errors.add(e);
              }
            },
            "B");
    a.start();
    b.start();
    a.join();
    b.join();

    assertTrue(errors.isEmpty(), errors.toString());
    assertNotEquals(0, handleBefore.get());
    assertEquals(
        handleBefore.get(),
        handleAfter.get(),
        "Thread B's Problem.close() destroyed a Variable created on thread A");
  }

  @Test
  void closingPoolOnOtherThreadThrows() {
    assertEquals(0, Variable.totalNativeMemoryUsage());

    try (var pool = new VariablePool();
        var otherThread = Executors.newSingleThreadExecutor()) {
      new Variable(1.0);

      var e = assertThrows(ExecutionException.class, () -> otherThread.submit(pool::close).get());
      var cause = assertInstanceOf(IllegalStateException.class, e.getCause());
      assertEquals("VariablePool must be closed on the thread that created it", cause.getMessage());
    }

    assertEquals(0, Variable.totalNativeMemoryUsage());
  }

  @Test
  void closingProblemOnOtherThreadThrows() {
    assertEquals(0, Variable.totalNativeMemoryUsage());

    try (var problem = new Problem();
        var otherThread = Executors.newSingleThreadExecutor()) {
      var x = problem.decisionVariable();
      problem.minimize(x.times(x));

      var e =
          assertThrows(ExecutionException.class, () -> otherThread.submit(problem::close).get());
      var cause = assertInstanceOf(IllegalStateException.class, e.getCause());
      assertEquals("VariablePool must be closed on the thread that created it", cause.getMessage());
    }

    assertEquals(0, Variable.totalNativeMemoryUsage());
  }

  @Test
  void closingPoolsOutOfOrderThrows() {
    assertEquals(0, Variable.totalNativeMemoryUsage());

    try (var outer = new VariablePool();
        var inner = new VariablePool()) {
      // Deliberately close the outer pool while the inner one is still open
      var e = assertThrows(IllegalStateException.class, outer::close);
      assertEquals("VariablePools must be closed in reverse order of creation", e.getMessage());
    }

    assertEquals(0, Variable.totalNativeMemoryUsage());
  }

  @Test
  void closingPoolTwiceThrows() {
    assertEquals(0, Variable.totalNativeMemoryUsage());

    // Closed manually instead of with try-with-resources, since try-with-resources closes exactly
    // once and so can't reach the double-close state this test checks
    var pool = new VariablePool();
    pool.close();
    var e = assertThrows(IllegalStateException.class, pool::close);
    assertEquals("VariablePool was already closed", e.getMessage());

    assertEquals(0, Variable.totalNativeMemoryUsage());
  }
}
