// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.time.Duration;
import java.util.EnumSet;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;
import org.wpilib.networktables.NetworkTableEvent.Kind;

class ListenerStorageTest {
  private final NetworkTableInstance m_inst = NetworkTableInstance.create();
  private final NetworkTableInstance.ListenerStorage m_storage =
      new NetworkTableInstance.ListenerStorage(m_inst);

  @AfterEach
  void tearDown() {
    m_storage.close();
    m_inst.close();
  }

  @ParameterizedTest
  @ValueSource(booleans = {false, true})
  void closePreventsRegistrationWhileInstanceIsStillValid(boolean startWorker) {
    if (startWorker) {
      assertNotEquals(0, m_storage.add(new String[] {"/"}, EnumSet.of(Kind.PUBLISH), e -> {}));
    }

    // Instance teardown closes listener storage before destroying the native instance.
    m_storage.close();
    assertTrue(m_inst.isValid());
    assertEquals(0, m_storage.add(new String[] {"/"}, EnumSet.of(Kind.PUBLISH), e -> {}));
    assertEquals(0, m_storage.add(m_inst.getHandle(), EnumSet.of(Kind.CONNECTION), e -> {}));
    assertEquals(0, m_storage.addLogger(LogMessage.INFO, 100, e -> {}));
  }

  @Test
  void interruptionReleasesPendingDrain() throws Exception {
    var started = new CompletableFuture<Thread>();
    var interrupt = new CompletableFuture<Void>();
    m_storage.add(
        new String[] {"/"},
        EnumSet.of(Kind.PUBLISH),
        e -> {
          started.complete(Thread.currentThread());
          interrupt.join();
          Thread.currentThread().interrupt();
        });

    try {
      m_inst.getEntry("/first").setDouble(1.0);
      Thread worker = started.get(30, TimeUnit.SECONDS);
      var drain = m_storage.requestDrain();
      interrupt.complete(null);
      assertTrue(worker.join(Duration.ofSeconds(30)));
      assertEquals(0, drain.getCount(), "Worker exited without releasing the drain");
    } finally {
      interrupt.complete(null);
    }
  }

  @Test
  void drainDuringCallbackWaitsForNextBatch() throws Exception {
    var entered = new LinkedBlockingQueue<String>();
    var resume = new Semaphore(0);
    m_storage.add(
        new String[] {"/"},
        EnumSet.of(Kind.PUBLISH),
        e -> {
          entered.add(e.topicInfo.name);
          resume.acquireUninterruptibly();
        });

    try {
      m_inst.getEntry("/first").setDouble(1.0);
      assertEquals("/first", entered.poll(30, TimeUnit.SECONDS));
      m_inst.getEntry("/second").setDouble(2.0);
      assertFalse(m_storage.waitForQueue(0));
      final var second = m_storage.requestDrain();
      resume.release();

      assertEquals("/second", entered.poll(30, TimeUnit.SECONDS));
      m_inst.getEntry("/third").setDouble(3.0);
      final var third = m_storage.requestDrain();
      resume.release();

      // The second batch has finished and the third callback cannot finish yet.
      assertEquals("/third", entered.poll(30, TimeUnit.SECONDS));
      assertEquals(0, second.getCount());
      assertEquals(1, third.getCount());
      resume.release();
      assertTrue(third.await(30, TimeUnit.SECONDS));
    } finally {
      resume.release(3);
    }
  }
}
