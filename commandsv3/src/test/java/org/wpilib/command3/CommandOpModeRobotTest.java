// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.Test;

class CommandOpModeRobotTest extends CommandTestBase {
  @Test
  void commandOpModeSchedulesOnlyOnStart() {
    m_opModeId = 1;
    m_opModeName = "Command OpMode";
    var command = Command.noRequirements(Coroutine::park).named("Command");

    var opMode = new CommandOpModeRobot.CommandOpMode(m_scheduler, command);
    opMode.disabledPeriodic();
    m_scheduler.run();
    assertFalse(m_scheduler.isScheduledOrRunning(command), "Should not schedule before start");

    opMode.start();
    m_scheduler.run();
    assertTrue(m_scheduler.isRunning(command), "Command should run once the opmode starts");
  }

  @Test
  void commandOpModeReschedulesOnEachRun() {
    m_opModeId = 1;
    m_opModeName = "Command OpMode";
    var startCount = new AtomicInteger();
    var command =
        Command.noRequirements(
                co -> {
                  startCount.incrementAndGet();
                  co.park();
                })
            .named("Command");

    // First run of the opmode
    var first = new CommandOpModeRobot.CommandOpMode(m_scheduler, command);
    first.start();
    m_scheduler.run();
    assertTrue(m_scheduler.isRunning(command));

    // The opmode closes (as CommandOpModeRobot reports), which cancels the command even though
    // it has no requirements and the same opmode is still selected
    m_scheduler.incrementOpModeGeneration();
    first.close();
    m_scheduler.run();
    assertFalse(m_scheduler.isRunning(command), "Command should be canceled when opmode closes");

    // A new instance of the same opmode schedules the command again
    var second = new CommandOpModeRobot.CommandOpMode(m_scheduler, command);
    second.start();
    m_scheduler.run();
    assertTrue(m_scheduler.isRunning(command), "Command should run again on the second start");
    assertEquals(2, startCount.get());
  }

  @Test
  @SuppressWarnings("PMD.AvoidAccessibilityAlteration")
  void opModeRobotHookIncrementsDefaultSchedulerGeneration() throws Exception {
    Class<?> hookClass = Class.forName("org.wpilib.framework.OpModeRobot$CommandV3SchedulerHook");
    var isAvailable = hookClass.getDeclaredMethod("isAvailable");
    isAvailable.setAccessible(true);
    assertTrue(
        (boolean) isAvailable.invoke(null),
        "OpModeRobot should detect org.wpilib.command3.Scheduler on the classpath");

    var increment = hookClass.getDeclaredMethod("incrementOpModeGeneration");
    increment.setAccessible(true);
    long before = Scheduler.getDefault().opModeGeneration();
    increment.invoke(null);
    assertEquals(before + 1, Scheduler.getDefault().opModeGeneration());
  }
}
