// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.time.Duration;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;
import org.junit.jupiter.api.Test;
import org.wpilib.hardware.hal.simulation.SystemcoreDataJNI;

class CallbackStoreTest {
  @Test
  void concurrentCallbacksCanCloseTheSameStore() throws InterruptedException {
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
                if (entered.await(5, TimeUnit.SECONDS)) {
                  store.get().close();
                  closed.incrementAndGet();
                }
              } catch (InterruptedException ex) {
                Thread.currentThread().interrupt();
              }
            },
            false);
    store.set(
        new CallbackStore(
            handle,
            uid -> {
              cancellations.incrementAndGet();
              SystemcoreDataJNI.cancelVInVoltageCallback(uid);
            }));

    var first = Thread.ofPlatform().daemon().start(() -> SystemcoreSim.setVInVoltage(10.0));
    var second = Thread.ofPlatform().daemon().start(() -> SystemcoreSim.setVInVoltage(11.0));
    assertTrue(first.join(Duration.ofSeconds(5)));
    assertTrue(second.join(Duration.ofSeconds(5)));
    store.get().close();
    SystemcoreSim.setVInVoltage(12.0);
    assertEquals(2, closed.get());
    assertEquals(1, cancellations.get());
  }
}
