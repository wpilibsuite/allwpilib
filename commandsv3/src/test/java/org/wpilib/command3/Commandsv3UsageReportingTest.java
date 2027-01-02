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
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.Supplier;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Nested;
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
import org.wpilib.driverstation.Gamepad;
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

  @Nested
  class ReportingInternals {
    @Test
    void reportsSlashDelimitedFeatureOnce() {
      Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.COMMAND_WITH_TIMEOUT);
      Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.COMMAND_WITH_TIMEOUT);

      assertEquals(
          List.of(
              Commandsv3UsageReporting.PREFIX
                  + "/"
                  + Commandsv3UsageReporting.COMMAND_WITH_TIMEOUT
                  + "="),
          m_usageReports);
    }

    @Test
    void reportsCountableUsageWithIncreasingCounts() {
      Commandsv3UsageReporting.reportCountable(Commandsv3UsageReporting.COMMAND_WITH_TIMEOUT);
      Commandsv3UsageReporting.reportCountable(Commandsv3UsageReporting.COMMAND_WITH_TIMEOUT);

      assertEquals(
          List.of(
              Commandsv3UsageReporting.PREFIX
                  + "/"
                  + Commandsv3UsageReporting.COMMAND_WITH_TIMEOUT
                  + "=1",
              Commandsv3UsageReporting.PREFIX
                  + "/"
                  + Commandsv3UsageReporting.COMMAND_WITH_TIMEOUT
                  + "=2"),
          m_usageReports);
    }
  }

  @Nested
  class Commands {
    @Test
    void commandFactoriesAndWrappersReportUsage() {
      Command command = command();

      // command.withTimeout() should call Command.waitFor and cause it to appear in usage reporting
      assertUsage("Command/WithTimeout", () -> command.withTimeout(Seconds.of(1)));
      assertTrue(m_usageReports.contains(Commandsv3UsageReporting.PREFIX + "/Command/WaitFor="));

      assertUsage("Command/Tunable", () -> command.tunableUsing(m_scheduler));
      assertNoUsage(() -> Command.noRequirements(_ -> {}));
      DummyMechanism mechanism = new DummyMechanism("UsageTest", m_scheduler);
      assertUsage("Command/Requiring (vararg)", () -> Command.requiring(mechanism));
      assertUsage("Command/Requiring (Collection)", () -> Command.requiring(List.of(mechanism)));
      assertUsage("Command/Parallel", () -> Command.parallel(command));
      assertUsage("Command/Race", () -> Command.race(command));
      assertUsage("Command/Sequence", () -> Command.sequence(command));
      assertUsage("Command/WaitUntil", () -> Command.waitUntil(() -> true));
      assertUsage("Command/WaitFor", () -> Command.waitFor(Seconds.of(1)));

      // command.until() should call Command.waitUntil and cause it to appear in usage reporting
      assertUsage("Command/Until", () -> command.until(() -> true));
      assertTrue(m_usageReports.contains(Commandsv3UsageReporting.PREFIX + "/Command/WaitUntil="));

      assertUsage("Command/AndThen", () -> command.andThen(command));
      assertUsage("Command/AlongWith", () -> command.alongWith(command));
      assertUsage("Command/RaceWith", () -> command.raceWith(command));
    }

    @Test
    void commandBuilderOptionsReportUsage() {
      assertUsage("Command/OnCancel", () -> Command.noRequirements(_ -> {}).whenCanceled(() -> {}));
      assertUsage("Command/OnExit", () -> Command.noRequirements(_ -> {}).whenExited(() -> {}));
      assertUsage("Command/Priority", () -> Command.noRequirements(_ -> {}).withPriority(1));
      assertUsage("Command/EndCondition", () -> Command.noRequirements(_ -> {}).until(() -> true));
    }
  }

  @Nested
  class Mechanisms {
    @Test
    void mechanismFactoriesReportUsageWithoutNestedFactoryReports() {
      DummyMechanism mechanism = new DummyMechanism("UsageTest", m_scheduler);

      assertUsage("Mechanism/Run", () -> mechanism.run(_ -> {}));
      assertUsage("Mechanism/RunRepeatedly", () -> mechanism.runRepeatedly(() -> {}));
      assertUsage("Mechanism/IdleForDuration", () -> mechanism.idleFor(Seconds.of(1)));
      assertFalse(m_usageReports.contains(Commandsv3UsageReporting.PREFIX + "/Mechanism/Idle="));
      assertUsage("Mechanism/IdleUntil", () -> mechanism.idleUntil(() -> true));
      assertFalse(m_usageReports.contains(Commandsv3UsageReporting.PREFIX + "/Mechanism/Idle="));
    }
  }

  @Nested
  class GroupsAndStateMachines {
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
              new ParallelGroupBuilder()
                  .requiring(command())
                  .optional(command())
                  .named("Deadline"));
      assertUsage(
          "SequentialGroup",
          () -> new SequentialGroupBuilder().andThen(command()).named("Sequence"));
      assertUsage("StateMachine", () -> new StateMachine("UsageTest"));
    }
  }

  @Nested
  class Triggers {
    @Test
    void triggerBindingsAndCombinatorsReportUsage() {
      Command command = command();

      assertUsage("Trigger/OnTrue", () -> assertNotNull(trigger().onTrue(command)));
      assertUsage("Trigger/IfTrue", () -> assertNotNull(trigger().ifTrue(command)));
      assertUsage("Trigger/OnFalse", () -> assertNotNull(trigger().onFalse(command)));
      assertUsage("Trigger/WhileTrue", () -> assertNotNull(trigger().whileTrue(command)));
      assertUsage("Trigger/WhileFalse", () -> assertNotNull(trigger().whileFalse(command)));
      assertUsage("Trigger/RetryWhileTrue", () -> assertNotNull(trigger().retryWhileTrue(command)));
      assertUsage(
          "Trigger/RetryWhileFalse", () -> assertNotNull(trigger().retryWhileFalse(command)));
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
      assertUsage(
          "Trigger/MultiPress", () -> assertNotNull(trigger().multiPress(2, Seconds.of(1))));
    }

    @Test
    void triggerCreationReportsGlobalScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.UNKNOWN;
      assertTriggerScope(
          Commandsv3UsageReporting.TRIGGER_SCOPE_GLOBAL,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerCreationReportsOpmodeScope() {
      m_opModeId = 1;
      m_robotMode = RobotMode.AUTONOMOUS;
      assertTriggerScope(
          Commandsv3UsageReporting.TRIGGER_SCOPE_OPMODE,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerCreationReportsCommandScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.AUTONOMOUS;
      Trigger[] trigger = new Trigger[1];
      assertTriggerScope(
          Commandsv3UsageReporting.TRIGGER_SCOPE_COMMAND,
          () -> {
            runInCommand(() -> trigger[0] = Commandsv3UsageReportingTest.this.trigger());
            return trigger[0];
          });
    }

    @Test
    void triggerCreationReportsAutonomousModeScopeAndSurvivesModeExit() {
      m_opModeId = 0;
      m_robotMode = RobotMode.AUTONOMOUS;
      assertTriggerScope(
          Commandsv3UsageReporting.TRIGGER_SCOPE_AUTONOMOUS,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerCreationReportsTeleopModeScopeAndSurvivesModeExit() {
      m_opModeId = 0;
      m_robotMode = RobotMode.TELEOPERATED;
      assertTriggerScope(
          Commandsv3UsageReporting.TRIGGER_SCOPE_TELEOP,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerCreationReportsUtilityModeScopeAndSurvivesModeExit() {
      m_opModeId = 0;
      m_robotMode = RobotMode.UTILITY;
      assertTriggerScope(
          Commandsv3UsageReporting.TRIGGER_SCOPE_UTILITY,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerBindingReportsGlobalScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.UNKNOWN;
      assertTriggerBinding(
          Commandsv3UsageReporting.TRIGGER_BINDING_GLOBAL,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerBindingReportsOpmodeScope() {
      m_opModeId = 1;
      m_robotMode = RobotMode.AUTONOMOUS;
      assertTriggerBinding(
          Commandsv3UsageReporting.TRIGGER_BINDING_OPMODE,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerBindingReportsAutonomousScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.AUTONOMOUS;
      assertTriggerBinding(
          Commandsv3UsageReporting.TRIGGER_BINDING_AUTONOMOUS,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerBindingReportsTeleopScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.TELEOPERATED;
      assertTriggerBinding(
          Commandsv3UsageReporting.TRIGGER_BINDING_TELEOP,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerBindingReportsUtilityScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.UTILITY;
      assertTriggerBinding(
          Commandsv3UsageReporting.TRIGGER_BINDING_UTILITY,
          Commandsv3UsageReportingTest.this::trigger);
    }

    @Test
    void triggerBindingReportsCommandScope() {
      AtomicBoolean commandRan = new AtomicBoolean(false);

      runInCommand(
          () -> {
            commandRan.set(true);
            assertTriggerBinding(
                Commandsv3UsageReporting.TRIGGER_BINDING_COMMAND,
                Commandsv3UsageReportingTest.this::trigger);
          });

      assertTrue(
          commandRan.get(), "Wrapper command did not execute to create a scoped trigger binding");
    }
  }

  @Nested
  class DefaultCommands {
    @Test
    void defaultCommandReportsGlobalScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.UNKNOWN;
      assertCountableUsage(
          Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_GLOBAL,
          Commandsv3UsageReportingTest.this::setDefaultCommand);
    }

    @Test
    void defaultCommandReportsOpmodeScope() {
      m_opModeId = 1;
      assertCountableUsage(
          Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_FOR_OPMODE,
          Commandsv3UsageReportingTest.this::setDefaultCommand);
    }

    @Test
    void defaultCommandReportsCommandScope() {
      m_opModeId = 0;
      assertCountableUsage(
          Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_FOR_COMMAND,
          () -> runInCommand(Commandsv3UsageReportingTest.this::setDefaultCommand));
    }

    @Test
    void defaultCommandReportsAutonomousModeScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.AUTONOMOUS;
      assertCountableUsage(
          Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_AUTONOMOUS_MODE,
          Commandsv3UsageReportingTest.this::setDefaultCommand);
    }

    @Test
    void defaultCommandReportsTeleopModeScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.TELEOPERATED;
      assertCountableUsage(
          Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_TELEOP_MODE,
          Commandsv3UsageReportingTest.this::setDefaultCommand);
    }

    @Test
    void defaultCommandReportsUtilityModeScope() {
      m_opModeId = 0;
      m_robotMode = RobotMode.UTILITY;
      assertCountableUsage(
          Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_UTILITY_MODE,
          Commandsv3UsageReportingTest.this::setDefaultCommand);
    }
  }

  @Nested
  class SchedulerTests {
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
    void schedulingReportsAutonomousModeScope() {
      m_robotMode = RobotMode.AUTONOMOUS;
      assertUsage("Schedule Scope/AutonomousMode", () -> m_scheduler.schedule(command()));
    }

    @Test
    void schedulerReportsTeleopModeScope() {
      m_robotMode = RobotMode.TELEOPERATED;
      assertUsage("Schedule Scope/TeleopMode", () -> m_scheduler.schedule(command()));
    }

    @Test
    void schedulerReportsUtilityModeScope() {
      m_robotMode = RobotMode.UTILITY;
      assertUsage("Schedule Scope/UtilityMode", () -> m_scheduler.schedule(command()));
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
      assertTrue(
          m_usageReports.contains(
              Commandsv3UsageReporting.PREFIX
                  + "/"
                  + Commandsv3UsageReporting.SCHEDULER_SIDELOAD
                  + "="));
      assertUsage("Scheduler/EventListener", () -> m_scheduler.addEventListener(_ -> {}));
    }

    @Test
    void schedulerRunReportsFrameworkUsage() {
      resetCapturedUsage();
      m_scheduler.run();
      assertEquals(List.of(Commandsv3UsageReporting.PREFIX + "="), m_usageReports);
    }

    @Test
    void schedulerFactoriesReportCounts() {
      assertCountableUsage("createIndependentScheduler", Scheduler::createIndependentScheduler);
    }

    @Test
    void schedulerProtoReportsUsage() {
      assertUsage(
          "Scheduler/Protobuf",
          () -> {
            SchedulerProto proto = new SchedulerProto();
            proto.pack(proto.createMessage(), m_scheduler);
          });
    }
  }

  @Nested
  class ButtonConstructors {
    @Test
    void buttonConstructorsReportCounts() {
      assertCountableUsage("CommandGamepad", () -> new CommandGamepad(m_scheduler, 0));
      assertCountableUsage("CommandGamepad", () -> new CommandGamepad(m_scheduler, new Gamepad(0)));
      assertCountableUsage("CommandJoystick", () -> new CommandJoystick(m_scheduler, 1));
      assertCountableUsage("InternalButton", InternalButton::new);
      assertCountableUsage(
          "JoystickButton", () -> new JoystickButton(DriverStation.getGenericHID(0), 1));
      assertCountableUsage("NetworkButton", () -> new NetworkButton(mock(BooleanSubscriber.class)));
      assertCountableUsage(
          "POVButton", () -> new POVButton(DriverStation.getGenericHID(0), POVDirection.UP));
    }
  }

  @Nested
  class TriggerFactories {
    @Test
    void robotModeTriggerFactoriesReportUsage() {
      assertUsage("RobotModeTriggers/Autonomous", RobotModeTriggers::autonomous);
      assertUsage("RobotModeTriggers/Teleop", RobotModeTriggers::teleop);
      assertUsage("RobotModeTriggers/Disabled", RobotModeTriggers::disabled);
      assertUsage("RobotModeTriggers/Utility", RobotModeTriggers::utility);
    }

    @Test
    void tunableTriggerFactoriesReportUsage() {
      TunableRegistry.registerBackend("/Commandsv3UsageReportingTest", new MockTunableBackend());

      EventLoop loop = new EventLoop();
      var tunable = Tunables.addDouble("Commandsv3UsageReportingTest", 0.0);
      assertUsage("TunableTriggers/Tuned", () -> TunableTriggers.tuned(m_scheduler, loop, tunable));
      assertUsage(
          "TunableTriggers/Tuned", () -> TunableTriggers.tuned(m_scheduler, loop, command()));
    }
  }

  @Nested
  class SysId {
    @Test
    void sysIdReportsUsage() {
      assertUsage(
          "SysId",
          () ->
              new SysIdRoutine(
                  SysIdRoutine.Config.defaults(),
                  new SysIdMechanism(_ -> {}, _ -> {}, mechanism())));
    }
  }

  private void assertUsage(String key, Runnable callsite) {
    resetCapturedUsage();
    callsite.run();
    assertTrue(
        m_usageReports.contains(Commandsv3UsageReporting.PREFIX + "/" + key + "="),
        key + " was not reported. Actual reports: " + m_usageReports);
  }

  private void assertNoUsage(Runnable callsite) {
    resetCapturedUsage();
    callsite.run();
    assertTrue(m_usageReports.isEmpty(), "Unexpected usage report: " + m_usageReports);
  }

  private void assertTriggerScope(String key, Supplier<Trigger> triggerFactory) {
    resetCapturedUsage();
    // Instantiate the trigger. We don't need to use the return value; we only care that the
    // constructor was called and performs usage reporting
    triggerFactory.get();

    List<String> scopeReports =
        m_usageReports.stream()
            .filter(
                report -> report.startsWith(Commandsv3UsageReporting.PREFIX + "/Trigger/Scope/"))
            .toList();
    assertEquals(
        List.of(Commandsv3UsageReporting.PREFIX + "/" + key + "="),
        scopeReports,
        "Expected exactly one trigger scope report. Actual reports: " + m_usageReports);
  }

  private void assertTriggerBinding(String key, Supplier<Trigger> triggerFactory) {
    resetCapturedUsage();
    Trigger trigger = triggerFactory.get();
    trigger.whileTrue(command());
    List<String> bindingReports =
        m_usageReports.stream()
            .filter(
                report -> report.startsWith(Commandsv3UsageReporting.PREFIX + "/Trigger/Binding/"))
            .toList();

    // Only one trigger binding is created per test case, so hardcoding for 1 is acceptable here.
    assertEquals(
        List.of(Commandsv3UsageReporting.PREFIX + "/" + key + "=1"),
        bindingReports,
        "Expected exactly one trigger binding report. Actual reports: " + m_usageReports);
  }

  private void assertCountableUsage(String key, Runnable callsite) {
    resetCapturedUsage();
    callsite.run();
    callsite.run();
    List<String> countableReports =
        m_usageReports.stream()
            .filter(report -> report.startsWith(Commandsv3UsageReporting.PREFIX + "/" + key + "="))
            .toList();
    assertEquals(
        List.of(
            Commandsv3UsageReporting.PREFIX + "/" + key + "=1",
            Commandsv3UsageReporting.PREFIX + "/" + key + "=2"),
        countableReports);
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
