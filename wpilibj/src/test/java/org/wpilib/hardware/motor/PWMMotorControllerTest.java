// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.motor;

import static org.junit.jupiter.api.Assertions.assertDoesNotThrow;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.hal.HAL;

class PWMMotorControllerTest {
  private static final class FakeMotor extends PWMMotorController {
    FakeMotor(int channel) {
      super(channel);
      setBoundsMicroseconds(2003, 1550, 1500, 1460, 999);
      setThrottle(0.0);
    }
  }

  @Test
  void testFollower() {
    HAL.initialize();
    try (FakeMotor motor0 = new FakeMotor(0);
        FakeMotor motor1 = new FakeMotor(1)) {
      motor1.follow(motor0);
      motor0.setThrottle(0.5);
      assertEquals(motor0.getThrottle(), motor1.getThrottle());

      motor1.unfollow();
      motor0.setThrottle(-0.5);
      assertNotEquals(motor0.getThrottle(), motor1.getThrottle());

      // Second unfollow() is a no-op
      motor1.unfollow();
    }
  }

  @Test
  void testRefollow() {
    HAL.initialize();
    try (FakeMotor motor0 = new FakeMotor(0);
        FakeMotor motor1 = new FakeMotor(1)) {
      motor1.follow(motor0);
      assertDoesNotThrow(() -> motor1.follow(motor0));
    }
  }

  @Test
  void testCannotFollowSelf() {
    HAL.initialize();
    try (FakeMotor motor = new FakeMotor(0)) {
      assertThrows(IllegalArgumentException.class, () -> motor.follow(motor));
    }
  }

  @Test
  void testTwoMotorFollowerCycle() {
    HAL.initialize();
    try (FakeMotor motor0 = new FakeMotor(0);
        FakeMotor motor1 = new FakeMotor(1)) {
      motor1.follow(motor0);
      assertThrows(IllegalArgumentException.class, () -> motor0.follow(motor1));
    }
  }

  @Test
  void testThreeMotorFollowerCycle() {
    HAL.initialize();
    try (FakeMotor motor0 = new FakeMotor(0);
        FakeMotor motor1 = new FakeMotor(1);
        FakeMotor motor2 = new FakeMotor(2)) {
      motor2.follow(motor1);
      motor1.follow(motor0);
      assertThrows(IllegalArgumentException.class, () -> motor0.follow(motor2));
    }
  }

  @Test
  void testThreeMotorFollowerSwitch() {
    HAL.initialize();
    try (FakeMotor motor0 = new FakeMotor(0);
        FakeMotor motor1 = new FakeMotor(1);
        FakeMotor motor2 = new FakeMotor(2)) {
      motor1.follow(motor0);
      motor2.follow(motor1);

      assertDoesNotThrow(() -> motor2.follow(motor0));
    }
  }

  @Test
  void testFollowerChain() {
    HAL.initialize();
    try (FakeMotor motor0 = new FakeMotor(0);
        FakeMotor motor1 = new FakeMotor(1);
        FakeMotor motor2 = new FakeMotor(2)) {
      motor1.follow(motor0);
      motor2.follow(motor1);

      motor0.setThrottle(0.5);
      assertEquals(motor0.getThrottle(), motor1.getThrottle());
      assertEquals(motor0.getThrottle(), motor2.getThrottle());
    }
  }

  @Test
  void testFollowerSwitchesLeaders() {
    HAL.initialize();
    try (FakeMotor motor0 = new FakeMotor(0);
        FakeMotor motor1 = new FakeMotor(1);
        FakeMotor motor2 = new FakeMotor(2)) {
      motor2.follow(motor0);
      motor2.follow(motor1);

      motor1.setThrottle(0.5);
      motor0.setThrottle(-0.5);
      assertEquals(motor1.getThrottle(), motor2.getThrottle());
    }
  }

  @Test
  void testLeaderCloseZeroesFollower() {
    HAL.initialize();
    FakeMotor motor0 = new FakeMotor(0);
    try (FakeMotor motor1 = new FakeMotor(1)) {
      motor1.follow(motor0);
      motor0.setThrottle(0.5);
      assertEquals(motor0.getThrottle(), motor1.getThrottle());
      motor0.close();
      assertEquals(motor1.getThrottle(), 0);
    }
  }
}
