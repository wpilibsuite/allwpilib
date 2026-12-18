// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.mockito.Mockito.mock;
import static org.wpilib.units.Units.Seconds;

import java.util.ArrayList;
import java.util.List;
import java.util.Set;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.wpilib.command3.button.CommandGamepad;
import org.wpilib.command3.button.CommandJoystick;
import org.wpilib.command3.button.InternalButton;
import org.wpilib.command3.button.JoystickButton;
import org.wpilib.command3.button.NetworkButton;
import org.wpilib.command3.button.POVButton;
import org.wpilib.command3.button.RobotModeTriggers;
import org.wpilib.command3.button.TunableTriggers;
import org.wpilib.command3.internal.Commandsv3UsageReporting;
import org.wpilib.command3.proto.SchedulerProto;
import org.wpilib.command3.sysid.SysIdRoutine;
import org.wpilib.command3.sysid.SysIdRoutine.SysIdMechanism;
import org.wpilib.driverstation.DriverStation;
import org.wpilib.driverstation.POVDirection;
import org.wpilib.event.EventLoop;
import org.wpilib.hardware.hal.RobotMode;
import org.wpilib.math.filter.Debouncer;
import org.wpilib.networktables.BooleanSubscriber;
import org.wpilib.tunable.MockTunableBackend;
import org.wpilib.tunable.TunableRegistry;
import org.wpilib.tunable.Tunables;
import org.wpilib.util.UsageReporting;

class Commandsv3UsageReportingTest extends CommandTestBase {
  private List<String> m_usageReports;

  @BeforeEach
  void captureUsageReports() {
    Commandsv3UsageReporting.clear();

    m_usageReports = new ArrayList<>();
    UsageReporting.setReportUsageImpl((name, value) -> m_usageReports.add(name + "=" + value));
  }

  @AfterEach
  void stopCapturingUsageReports() {
    UsageReporting.setReportUsageImpl(null);
    Commandsv3UsageReporting.clear();
  }

  @Test
  void reportsSlashDelimitedFeatureOnce() {
    Commandsv3UsageReporting.reportUsage("UsageReportingTest/SlashDelimited");
    Commandsv3UsageReporting.reportUsage("UsageReportingTest/SlashDelimited");

    assertEquals(List.of("Commands v3/UsageReportingTest/SlashDelimited="), m_usageReports);
  }

  @Test
  void reportsCountableUsageWithIncreasingCounts() {
    Commandsv3UsageReporting.reportCountable("UsageReportingTest/Countable");
    Commandsv3UsageReporting.reportCountable("UsageReportingTest/Countable");

    assertEquals(
        List.of(
            "Commands v3/UsageReportingTest/Countable=1",
            "Commands v3/UsageReportingTest/Countable=2"),
        m_usageReports);
  }

  @Test
  void commandFactoriesAndWrappersReportUsage() {
    Command command = command();

    assertUsage("Command/WithTimeout", () -> command.withTimeout(Seconds.of(1)));
    assertFalse(m_usageReports.contains("Commands v3/Command/WaitFor="));
    assertUsage("Command/Tunable", () -> command.tunableUsing(m_scheduler));
    assertNoUsage(() -> Command.noRequirements(_ -> {}));
    DummyMechanism mechanism = new DummyMechanism("UsageTest", m_scheduler);
    assertUsage("Command/Requiring (vararg)", () -> Command.requiring(mechanism));
    assertUsage("Command/Requiring (Collection)", () -> Command.requiring(List.of(mechanism)));
    assertUsage("Command/Parallel", () -> Command.parallel(command));
    assertUsage("Command/Race", () -> Command.race(command));
    assertUsage("Command/Sequence", () -> Command.sequence(command));
    assertNoUsage(() -> Command.waitUntil(() -> true));
    assertNoUsage(() -> Command.waitFor(Seconds.of(1)));
    assertUsage("Command/Until", () -> command.until(() -> true));
    assertFalse(m_usageReports.contains("Commands v3/Command/WaitUntil="));
    assertUsage("Command/AndThen", () -> command.andThen(command));
    assertUsage("Command/AlongWith", () -> command.alongWith(command));
    assertUsage("Command/RaceWith", () -> command.raceWith(command));
  }

  @Test
  void mechanismFactoriesReportUsageWithoutNestedFactoryReports() {
    DummyMechanism mechanism = new DummyMechanism("UsageTest", m_scheduler);

    assertUsage("Mechanism/Run", () -> mechanism.run(_ -> {}));
    assertUsage("Mechanism/RunRepeatedly", () -> mechanism.runRepeatedly(() -> {}));
    assertUsage("Mechanism/IdleForDuration", () -> mechanism.idleFor(Seconds.of(1)));
    assertFalse(m_usageReports.contains("Commands v3/Mechanism/Idle="));
    assertUsage("Mechanism/IdleUntil", () -> mechanism.idleUntil(() -> true));
    assertFalse(m_usageReports.contains("Commands v3/Mechanism/Idle="));
  }

  @Test
  void commandBuilderOptionsReportUsage() {
    assertUsage("Command/OnCancel", () -> Command.noRequirements(_ -> {}).whenCanceled(() -> {}));
    assertUsage("Command/OnExit", () -> Command.noRequirements(_ -> {}).whenExited(() -> {}));
    assertUsage("Command/Priority", () -> Command.noRequirements(_ -> {}).withPriority(1));
    assertUsage("Command/EndCondition", () -> Command.noRequirements(_ -> {}).until(() -> true));
  }

  @Test
  void groupAndStateMachineConstructorsReportUsage() {
    assertUsage(
        "ParallelGroup/Traditional",
        () -> new ParallelGroupBuilder().requiring(command()).named("Parallel"));
    assertUsage(
        "ParallelGroup/Race", () -> new ParallelGroupBuilder().optional(command()).named("Race"));
    assertUsage(
        "ParallelGroup/Deadline",
        () ->
            new ParallelGroupBuilder().requiring(command()).optional(command()).named("Deadline"));
    assertUsage(
        "SequentialGroup", () -> new SequentialGroupBuilder().andThen(command()).named("Sequence"));
    assertUsage("StateMachine", () -> new StateMachine("UsageTest"));
  }

  @Test
  void triggerBindingsAndCombinatorsReportUsage() {
    Command command = command();

    assertUsage("Trigger/OnTrue", () -> assertNotNull(trigger().onTrue(command)));
    assertUsage("Trigger/IfTrue", () -> assertNotNull(trigger().ifTrue(command)));
    assertUsage("Trigger/OnFalse", () -> assertNotNull(trigger().onFalse(command)));
    assertUsage("Trigger/WhileTrue", () -> assertNotNull(trigger().whileTrue(command)));
    assertUsage("Trigger/WhileFalse", () -> assertNotNull(trigger().whileFalse(command)));
    assertUsage("Trigger/RetryWhileTrue", () -> assertNotNull(trigger().retryWhileTrue(command)));
    assertUsage("Trigger/RetryWhileFalse", () -> assertNotNull(trigger().retryWhileFalse(command)));
    assertUsage("Trigger/ToggleOnTrue", () -> assertNotNull(trigger().toggleOnTrue(command)));
    assertUsage("Trigger/ToggleOnFalse", () -> assertNotNull(trigger().toggleOnFalse(command)));
    assertUsage("Trigger/And", () -> assertNotNull(trigger().and(() -> true)));
    assertUsage("Trigger/Or", () -> assertNotNull(trigger().or(() -> true)));
    assertUsage("Trigger/Negate", () -> assertNotNull(trigger().negate()));
    assertUsage(
        "Trigger/Debounce",
        () -> assertNotNull(trigger().debounce(Seconds.of(0.1), Debouncer.DebounceType.RISING)));
    assertUsage("Trigger/RisingEdge", () -> assertNotNull(trigger().risingEdge()));
    assertUsage("Trigger/FallingEdge", () -> assertNotNull(trigger().fallingEdge()));
    assertUsage("Trigger/MultiPress", () -> assertNotNull(trigger().multiPress(2, Seconds.of(1))));
  }

  @Test
  void triggerCreationReportsGlobalScope() {
    m_opModeId = 0;
    m_robotMode = RobotMode.UNKNOWN;
    assertUsage("Trigger/Creation Scope/Global", this::trigger);
  }

  @Test
  void triggerCreationReportsOpmodeScope() {
    m_opModeId = 1;
    assertUsage("Trigger/Creation Scope/Opmode", this::trigger);
  }

  @Test
  void triggerCreationReportsCommandScope() {
    m_opModeId = 0;
    assertUsage("Trigger/Creation Scope/Command", () -> runInCommand(this::trigger));
  }

  @Test
  void defaultCommandReportsGlobalScope() {
    m_opModeId = 0;
    m_robotMode = RobotMode.UNKNOWN;
    assertCountableUsage("Default Command Scope/Global", this::setDefaultCommand);
  }

  @Test
  void defaultCommandReportsOpmodeScope() {
    m_opModeId = 1;
    assertCountableUsage("Default Command Scope/ForOpmode", this::setDefaultCommand);
  }

  @Test
  void defaultCommandReportsCommandScope() {
    m_opModeId = 0;
    assertCountableUsage(
        "Default Command Scope/ForCommand", () -> runInCommand(this::setDefaultCommand));
  }

  @Test
  void defaultCommandReportsAutonomousModeScope() {
    m_opModeId = 0;
    m_robotMode = RobotMode.AUTONOMOUS;
    assertCountableUsage("Default Command Scope/AutonomousMode", this::setDefaultCommand);
  }

  @Test
  void defaultCommandReportsTeleopModeScope() {
    m_opModeId = 0;
    m_robotMode = RobotMode.TELEOPERATED;
    assertCountableUsage("Default Command Scope/TeleopMode", this::setDefaultCommand);
  }

  @Test
  void defaultCommandReportsUtilityModeScope() {
    m_opModeId = 0;
    m_robotMode = RobotMode.UTILITY;
    assertCountableUsage("Default Command Scope/UtilityMode", this::setDefaultCommand);
  }

  @Test
  void schedulingReportsGlobalScope() {
    m_opModeId = 0;
    m_robotMode = RobotMode.UNKNOWN;
    assertUsage("Schedule Scope/Global", () -> m_scheduler.schedule(command()));
  }

  @Test
  void schedulingReportsOpmodeScope() {
    m_opModeId = 1;
    assertUsage("Schedule Scope/Opmode", () -> m_scheduler.schedule(command()));
  }

  @Test
  void schedulingReportsCommandScope() {
    m_opModeId = 0;
    assertUsage(
        "Schedule Scope/Command", () -> runInCommand(() -> m_scheduler.schedule(command())));
  }

  @Test
  void schedulerCallbacksAndListenersReportUsage() {
    assertUsage("Scheduler/Sideload", () -> m_scheduler.sideload(_ -> {}));
    assertUsage("Scheduler/AddPeriodic", () -> m_scheduler.addPeriodic(() -> {}));
    assertTrue(m_usageReports.contains("Commands v3/Scheduler/Sideload="));
    assertUsage("Scheduler/EventListener", () -> m_scheduler.addEventListener(_ -> {}));
  }

  @Test
  void schedulerRunReportsFrameworkUsage() {
    resetCapturedUsage();
    m_scheduler.run();
    assertEquals(List.of("Commands v3="), m_usageReports);
  }

  @Test
  void countableFactoriesAndButtonConstructorsReportCounts() {
    assertCountableUsage("createIndependentScheduler", Scheduler::createIndependentScheduler);
    assertCountableUsage("CommandGamepad", () -> new CommandGamepad(m_scheduler, 0));
    assertCountableUsage("CommandJoystick", () -> new CommandJoystick(m_scheduler, 1));
    assertCountableUsage("InternalButton", InternalButton::new);
    assertCountableUsage(
        "JoystickButton", () -> new JoystickButton(DriverStation.getGenericHID(0), 1));
    assertCountableUsage("NetworkButton", () -> new NetworkButton(mock(BooleanSubscriber.class)));
    assertCountableUsage(
        "POVButton", () -> new POVButton(DriverStation.getGenericHID(0), POVDirection.UP));
  }

  @Test
  void robotModeAndTunableTriggerFactoriesReportUsage() {
    TunableRegistry.registerBackend("/Commandsv3UsageReportingTest", new MockTunableBackend());

    assertUsage("RobotModeTriggers/Autonomous", RobotModeTriggers::autonomous);
    assertUsage("RobotModeTriggers/Teleop", RobotModeTriggers::teleop);
    assertUsage("RobotModeTriggers/Disabled", RobotModeTriggers::disabled);
    assertUsage("RobotModeTriggers/Utility", RobotModeTriggers::utility);

    EventLoop loop = new EventLoop();
    var tunable = Tunables.addDouble("Commandsv3UsageReportingTest", 0.0);
    assertUsage("TunableTriggers/Tuned", () -> TunableTriggers.tuned(m_scheduler, loop, tunable));
    assertUsage("TunableTriggers/Tuned", () -> TunableTriggers.tuned(m_scheduler, loop, command()));
  }

  @Test
  void schedulerProtoAndSysIdReportUsage() {
    assertUsage(
        "Scheduler/Protobuf",
        () -> {
          SchedulerProto proto = new SchedulerProto();
          proto.pack(proto.createMessage(), m_scheduler);
        });
    assertUsage(
        "SysId",
        () ->
            new SysIdRoutine(
                SysIdRoutine.Config.defaults(), new SysIdMechanism(_ -> {}, _ -> {}, mechanism())));
  }

  private void assertUsage(String key, Runnable callsite) {
    resetCapturedUsage();
    callsite.run();
    assertTrue(
        m_usageReports.contains("Commands v3/" + key + "="),
        key + " was not reported. Actual reports: " + m_usageReports);
  }

  private void assertNoUsage(Runnable callsite) {
    resetCapturedUsage();
    callsite.run();
    assertTrue(m_usageReports.isEmpty(), "Unexpected usage report: " + m_usageReports);
  }

  private void assertCountableUsage(String key, Runnable callsite) {
    resetCapturedUsage();
    callsite.run();
    callsite.run();
    List<String> countableReports =
        m_usageReports.stream()
            .filter(report -> report.startsWith("Commands v3/" + key + "="))
            .toList();
    assertEquals(
        List.of("Commands v3/" + key + "=1", "Commands v3/" + key + "=2"), countableReports);
  }

  private void resetCapturedUsage() {
    m_usageReports.clear();
    Commandsv3UsageReporting.clear();
  }

  private Trigger trigger() {
    return new Trigger(m_scheduler, m_scheduler.getDefaultEventLoop(), () -> false);
  }

  private DummyMechanism mechanism() {
    return new DummyMechanism("UsageTest", m_scheduler);
  }

  private void setDefaultCommand() {
    DummyMechanism mechanism = mechanism();
    m_scheduler.setDefaultCommand(mechanism, requiringCommand(mechanism));
  }

  private Command command() {
    return new Command() {
      @Override
      public void run(Coroutine coroutine) {}

      @Override
      public String name() {
        return "UsageTest";
      }

      @Override
      public Set<Mechanism> requirements() {
        return Set.of();
      }
    };
  }

  private Command requiringCommand(Mechanism mechanism) {
    return new Command() {
      @Override
      public void run(Coroutine coroutine) {}

      @Override
      public String name() {
        return "UsageTest";
      }

      @Override
      public Set<Mechanism> requirements() {
        return Set.of(mechanism);
      }
    };
  }

  private void runInCommand(Runnable callback) {
    m_scheduler.schedule(
        new Command() {
          @Override
          public void run(Coroutine coroutine) {
            callback.run();
          }

          @Override
          public String name() {
            return "UsageTest";
          }

          @Override
          public Set<Mechanism> requirements() {
            return Set.of();
          }
        });
    m_scheduler.run();
  }
}
