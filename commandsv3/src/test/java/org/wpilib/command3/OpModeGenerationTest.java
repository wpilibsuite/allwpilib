// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.Test;

/**
 * Tests for opmode-scoped bindings being invalidated when {@link
 * RobotStateFetcher#getOpModeGeneration()} changes.
 */
class OpModeGenerationTest extends CommandTestBase {
  @Test
  void rebindingAfterOpModeCloseDoesNotDuplicate() {
    // Trigger created outside any opmode (eg a cached gamepad button in the robot constructor),
    // so its own lifetime is global
    var signal = new AtomicBoolean(false);
    var trigger = new Trigger(m_scheduler, signal::get);

    // First run of the opmode binds a command
    m_opModeId = 1;
    m_opModeName = "OpMode";
    var firstRunCount = new AtomicInteger();
    trigger.onTrue(Command.noRequirements(_ -> firstRunCount.incrementAndGet()).named("First"));

    // Opmode instance closes, then the same opmode is recreated and binds again
    m_opModeGeneration++;
    var secondRunCount = new AtomicInteger();
    trigger.onTrue(Command.noRequirements(_ -> secondRunCount.incrementAndGet()).named("Second"));

    signal.set(true);
    m_scheduler.run();

    assertEquals(0, firstRunCount.get(), "Binding from the closed opmode should have been removed");
    assertEquals(1, secondRunCount.get(), "Binding from the new opmode should have run once");
  }

  @Test
  void bindingsPersistWithoutOpModeClose() {
    // Programs that never report opmode closes keep the existing behavior: bindings stay active
    // for as long as the opmode is selected
    var signal = new AtomicBoolean(false);
    var trigger = new Trigger(m_scheduler, signal::get);

    m_opModeId = 1;
    m_opModeName = "OpMode";
    var firstRunCount = new AtomicInteger();
    trigger.onTrue(Command.noRequirements(_ -> firstRunCount.incrementAndGet()).named("First"));
    var secondRunCount = new AtomicInteger();
    trigger.onTrue(Command.noRequirements(_ -> secondRunCount.incrementAndGet()).named("Second"));

    signal.set(true);
    m_scheduler.run();

    assertEquals(1, firstRunCount.get());
    assertEquals(1, secondRunCount.get());
  }

  @Test
  void triggeredCommandCanceledWhenOpModeClosed() {
    var signal = new AtomicBoolean(false);
    var trigger = new Trigger(m_scheduler, signal::get);

    m_opModeId = 1;
    m_opModeName = "OpMode";
    var command = Command.noRequirements(Coroutine::park).named("Command");
    trigger.whileTrue(command);

    signal.set(true);
    m_scheduler.run();
    assertTrue(m_scheduler.isRunning(command), "Command should have started when triggered");

    // The same opmode stays selected, but the instance that created the binding was closed
    m_opModeGeneration++;
    m_scheduler.run();
    assertFalse(
        m_scheduler.isRunning(command), "Command should have been canceled when opmode closed");
  }

  @Test
  void manuallyScheduledCommandCanceledWhenOpModeClosed() {
    m_opModeId = 1;
    m_opModeName = "OpMode";
    var command = Command.noRequirements(Coroutine::park).named("Command");
    m_scheduler.schedule(command);
    m_scheduler.run();
    assertTrue(m_scheduler.isRunning(command), "Command should be running");

    m_opModeGeneration++;
    m_scheduler.run();
    assertFalse(
        m_scheduler.isRunning(command), "Command should have been canceled when opmode closed");
  }

  @Test
  void schedulingFromCancellationCallbackDuringOpModeCloseDoesNotThrow() {
    m_opModeId = 1;
    m_opModeName = "OpMode";
    var feedback = Command.noRequirements(Coroutine::park).named("Feedback");
    var drive =
        Command.noRequirements(Coroutine::park)
            .whenCanceled(() -> m_scheduler.schedule(feedback))
            .named("Drive");
    var other = Command.noRequirements(Coroutine::park).named("Other");

    m_scheduler.schedule(drive);
    m_scheduler.schedule(other);
    m_scheduler.run();
    assertTrue(m_scheduler.isRunning(drive));
    assertTrue(m_scheduler.isRunning(other));

    // Close the opmode while keeping the same opmode selected. Canceling drive schedules feedback
    // into m_activeBindings; this must not trigger ConcurrentModificationException.
    m_opModeGeneration++;
    m_scheduler.run();

    assertFalse(m_scheduler.isRunning(drive));
    assertFalse(m_scheduler.isRunning(other));
    assertTrue(m_scheduler.isRunning(feedback));
  }
}
