// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicLong;
import java.util.function.Supplier;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.wpilib.driverstation.RobotState;
import org.wpilib.framework.OpModeRobot;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.RobotMode;
import org.wpilib.opmode.OpMode;
import org.wpilib.simulation.DriverStationSim;
import org.wpilib.simulation.SimHooks;

@ResourceLock("timing")
class OpModeRobotHookTest {
  private static final class MockPlainRobot extends OpModeRobot {
    private final Runnable m_robotPeriodic;

    MockPlainRobot(Supplier<OpMode> opModeFactory, Runnable robotPeriodic) {
      m_robotPeriodic = robotPeriodic;
      addOpMode(RobotMode.TELEOPERATED, "TestOpMode", opModeFactory);
      publishOpModes();
    }

    @Override
    public void robotPeriodic() {
      m_robotPeriodic.run();
    }
  }

  private static final class MockCommandRobot extends CommandOpModeRobot {
    MockCommandRobot(Scheduler scheduler) {
      super(scheduler);
      addOpMode(RobotMode.TELEOPERATED, "TestOpMode", () -> new OpMode() {});
      publishOpModes();
    }
  }

  @BeforeEach
  void setUp() {
    HAL.initialize();
    SimHooks.pauseTiming();
    SimHooks.setProgramStarted(false);
    DriverStationSim.resetData();
    // MockHardwareExtension sets a mock RobotStateFetcher before every test; restore the real DS
    // fetcher so Scheduler.getDefault() tracks DriverStationSim state.
    RobotStateFetcher.setFetcher(new RobotStateFetcher.DriverStationRobotStateFetcher());
  }

  @AfterEach
  @SuppressWarnings("PMD.AvoidAccessibilityAlteration")
  void tearDown() throws ReflectiveOperationException {
    RobotState.clearOpModes();
    SimHooks.resumeTiming();
    var field = RobotState.class.getDeclaredField("m_userProgramStarted");
    field.setAccessible(true);
    field.set(null, false);
  }

  @Test
  void plainOpModeRobotIncrementsOpModeGenerationOnClose() throws Exception {
    long initialGeneration = OpModeRobot.getOpModeGeneration();
    var closeCalled = new AtomicBoolean(false);
    var generationInClose = new AtomicLong(-1);

    Supplier<OpMode> opModeFactory =
        () ->
            new OpMode() {
              @Override
              public void close() {
                closeCalled.set(true);
                generationInClose.set(OpModeRobot.getOpModeGeneration());
              }
            };

    try (var robot = new MockPlainRobot(opModeFactory, () -> {})) {
      DriverStationSim.setDsAttached(true);
      Thread robotThread = new Thread(robot::startCompetition);
      robotThread.start();
      SimHooks.waitForProgramStart();

      try {
        long opModeId = DriverStationSim.getOpModeOptions()[0].id;
        DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
        DriverStationSim.setOpMode(opModeId);
        DriverStationSim.setEnabled(true);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        assertEquals(initialGeneration, OpModeRobot.getOpModeGeneration());

        // Disable while keeping the same opmode selected, which closes the opmode instance.
        DriverStationSim.setEnabled(false);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        assertEquals(initialGeneration + 1, OpModeRobot.getOpModeGeneration());
        assertTrue(closeCalled.get(), "OpMode.close() should have run");
        assertEquals(
            initialGeneration + 1,
            generationInClose.get(),
            "Generation should be incremented before OpMode.close() runs");
      } finally {
        robot.endCompetition();
        robotThread.join();
      }
    }
  }

  @Test
  void plainOpModeRobotCleansUpOpmodeBindingsAcrossDisableEnable() throws Exception {
    var signal = new AtomicBoolean(false);
    var trigger = new Trigger(Scheduler.getDefault(), signal::get);
    var instanceCounter = new AtomicInteger();
    var firstRunCount = new AtomicInteger();
    var secondRunCount = new AtomicInteger();

    Supplier<OpMode> opModeFactory =
        () -> {
          int instance = instanceCounter.incrementAndGet();
          var counter = instance == 1 ? firstRunCount : secondRunCount;
          trigger.onTrue(Command.noRequirements(_ -> counter.incrementAndGet()).named("Run"));
          return new OpMode() {};
        };

    try (var robot = new MockPlainRobot(opModeFactory, () -> Scheduler.getDefault().run())) {
      DriverStationSim.setDsAttached(true);
      Thread robotThread = new Thread(robot::startCompetition);
      robotThread.start();
      SimHooks.waitForProgramStart();

      try {
        long opModeId = DriverStationSim.getOpModeOptions()[0].id;

        // First enable constructs and starts instance 1
        DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
        DriverStationSim.setOpMode(opModeId);
        DriverStationSim.setEnabled(true);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        // Disable closes instance 1, incrementing opmode generation
        DriverStationSim.setEnabled(false);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        // Re-enable with the same opmode selected constructs instance 2
        DriverStationSim.setEnabled(true);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        // Rising edge should only fire instance 2's binding
        signal.set(true);
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        assertEquals(0, firstRunCount.get(), "Closed opmode's binding should have been removed");
        assertEquals(1, secondRunCount.get(), "New opmode's binding should have run once");

        // Disable and step once more so instance 2's binding is cleaned up from
        // Scheduler.getDefault()
        DriverStationSim.setEnabled(false);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);
      } finally {
        robot.endCompetition();
        robotThread.join();
      }
    }
  }

  @Test
  void commandOpModeRobotCleansUpCustomSchedulerBindingsWithoutDoubleIncrement() throws Exception {
    Scheduler customScheduler = Scheduler.createIndependentScheduler();
    long initialGeneration = OpModeRobot.getOpModeGeneration();
    var command = Command.noRequirements(Coroutine::park).named("Park");
    var trigger = new Trigger(customScheduler, () -> true);

    try (var robot = new MockCommandRobot(customScheduler)) {
      DriverStationSim.setDsAttached(true);
      Thread robotThread = new Thread(robot::startCompetition);
      robotThread.start();
      SimHooks.waitForProgramStart();

      try {
        long opModeId = DriverStationSim.getOpModeOptions()[0].id;
        DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
        DriverStationSim.setOpMode(opModeId);
        DriverStationSim.setEnabled(true);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        // Bind a command while the opmode is selected.
        trigger.whileTrue(command);
        customScheduler.run();
        assertTrue(customScheduler.isRunning(command));

        DriverStationSim.setEnabled(false);
        DriverStationSim.notifyNewData();
        SimHooks.stepTiming(OpModeRobot.DEFAULT_PERIOD);

        assertEquals(initialGeneration + 1, OpModeRobot.getOpModeGeneration());
        customScheduler.run();
        assertFalse(
            customScheduler.isRunning(command),
            "Custom scheduler command should be canceled when opmode closes");
      } finally {
        robot.endCompetition();
        robotThread.join();
      }
    }
  }
}
