// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.util;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertDoesNotThrow;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;

public class WPIUtilJNITest {
  @BeforeEach
  public void disableMockTimeBeforeEach() {
    WPIUtilJNI.disableMockTime();
  }

  @AfterEach
  public void disableMockTimeAfterEach() {
    WPIUtilJNI.disableMockTime();
  }

  @Test
  public void testEnableMockTimeResetsMockAndProgramStartTime() {
    WPIUtilJNI.setMockTime(1234L);

    WPIUtilJNI.enableMockTime();

    assertEquals(0L, WPIUtilJNI.now());
    assertEquals(0L, WPIUtilJNI.getProgramStartTime());
  }

  @Test
  public void testSetMockTimeDoesNotChangeProgramStartTime() {
    WPIUtilJNI.enableMockTime();

    WPIUtilJNI.setMockTime(1234L);

    assertEquals(1234L, WPIUtilJNI.now());
    assertEquals(0L, WPIUtilJNI.getProgramStartTime());
  }

  @Test
  public void testNow() {
    assertDoesNotThrow(WPIUtilJNI::now);
  }

  @Test
  public void testDestroyedEventStaysInvalidAfterWait() throws Exception {
    int event = WPIUtilJNI.makeEvent(false, false);
    var started = new CountDownLatch(1);
    var waiter =
        new FutureTask<>(
            () -> {
              started.countDown();
              return WPIUtilJNI.waitForObjectsTimeout(new int[] {event}, 2.0);
            });
    try {
      new Thread(waiter).start();
      started.await();
      assertThrows(TimeoutException.class, () -> waiter.get(10, TimeUnit.MILLISECONDS));
    } finally {
      WPIUtilJNI.destroyEvent(event);
    }

    assertArrayEquals(new int[] {event | Integer.MIN_VALUE}, waiter.get());
    assertThrows(InterruptedException.class, () -> WPIUtilJNI.waitForObjectTimeout(event, 0));
  }

  @Test
  public void testGetProgramStartTime() {
    long startTime = WPIUtilJNI.getProgramStartTime();

    assertEquals(startTime, WPIUtilJNI.getProgramStartTime());
  }

  @Test
  public void testDisableMockTimeRestoresProgramStartTime() {
    final long startTime = WPIUtilJNI.getProgramStartTime();

    WPIUtilJNI.enableMockTime();
    assertEquals(0L, WPIUtilJNI.getProgramStartTime());

    WPIUtilJNI.disableMockTime();

    assertEquals(startTime, WPIUtilJNI.getProgramStartTime());
    assertTrue(WPIUtilJNI.now() >= startTime);
  }
}
