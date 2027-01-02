// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.internal;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.function.Function;
import org.wpilib.annotation.MaxLength;
import org.wpilib.util.UsageReporting;

/**
 * Utility class for reporting usage statistics of the Command v3 framework. Functions in this class
 * are intended for internal use by the framework and should not be called directly by user code.
 */
@SuppressWarnings("doclint")
public final class Commandsv3UsageReporting {
  public static final String PREFIX = "Commands v3";

  // Usage reporting is limited to 64 characters. All commandsv3 usage reporting starts with
  // "Commands v3/", which is 12 characters long.
  private static final int MAX_KEY_LENGTH = 64 - 12;

  public static final String COMMAND_WITH_TIMEOUT = "Command/WithTimeout";
  public static final String COMMAND_TUNABLE = "Command/Tunable";
  public static final String COMMAND_REQUIRING_VARARG = "Command/Requiring (vararg)";
  public static final String COMMAND_REQUIRING_COLLECTION = "Command/Requiring (Collection)";
  public static final String COMMAND_PARALLEL = "Command/Parallel";
  public static final String COMMAND_RACE = "Command/Race";
  public static final String COMMAND_SEQUENCE = "Command/Sequence";
  public static final String COMMAND_UNTIL = "Command/Until";
  public static final String COMMAND_WAIT_UNTIL = "Command/WaitUntil";
  public static final String COMMAND_WAIT_FOR = "Command/WaitFor";
  public static final String COMMAND_AND_THEN = "Command/AndThen";
  public static final String COMMAND_ALONG_WITH = "Command/AlongWith";
  public static final String COMMAND_RACE_WITH = "Command/RaceWith";
  public static final String COMMAND_ON_CANCEL = "Command/OnCancel";
  public static final String COMMAND_ON_EXIT = "Command/OnExit";
  public static final String COMMAND_PRIORITY = "Command/Priority";
  public static final String COMMAND_END_CONDITION = "Command/EndCondition";

  public static final String MECHANISM_RUN = "Mechanism/Run";
  public static final String MECHANISM_RUN_REPEATEDLY = "Mechanism/RunRepeatedly";
  public static final String MECHANISM_IDLE_FOR_DURATION = "Mechanism/IdleForDuration";
  public static final String MECHANISM_IDLE_UNTIL = "Mechanism/IdleUntil";

  public static final String PARALLEL_GROUP_TRADITIONAL = "ParallelGroup/Traditional";
  public static final String PARALLEL_GROUP_RACE = "ParallelGroup/Race";
  public static final String PARALLEL_GROUP_DEADLINE = "ParallelGroup/Deadline";

  public static final String CREATE_INDEPENDENT_SCHEDULER = "createIndependentScheduler";
  public static final String DEFAULT_COMMAND_SCOPE_GLOBAL = "Default Command Scope/Global";
  public static final String DEFAULT_COMMAND_SCOPE_FOR_OPMODE = "Default Command Scope/ForOpmode";
  public static final String DEFAULT_COMMAND_SCOPE_FOR_COMMAND = "Default Command Scope/ForCommand";
  public static final String DEFAULT_COMMAND_SCOPE_AUTONOMOUS_MODE =
      "Default Command Scope/AutonomousMode";
  public static final String DEFAULT_COMMAND_SCOPE_TELEOP_MODE = "Default Command Scope/TeleopMode";
  public static final String DEFAULT_COMMAND_SCOPE_UTILITY_MODE =
      "Default Command Scope/UtilityMode";
  public static final String SCHEDULE_SCOPE_COMMAND = "Schedule Scope/Command";
  public static final String SCHEDULE_SCOPE_OPMODE = "Schedule Scope/Opmode";
  public static final String SCHEDULER_SCOPE_AUTO = "Schedule Scope/AutonomousMode";
  public static final String SCHEDULER_SCOPE_TELEOP = "Schedule Scope/TeleopMode";
  public static final String SCHEDULER_SCOPE_UTILITY = "Schedule Scope/UtilityMode";
  public static final String SCHEDULE_SCOPE_GLOBAL = "Schedule Scope/Global";
  public static final String SCHEDULER_SIDELOAD = "Scheduler/Sideload";
  public static final String SCHEDULER_ADD_PERIODIC = "Scheduler/AddPeriodic";
  public static final String SCHEDULER_EVENT_LISTENER = "Scheduler/EventListener";
  public static final String SCHEDULER_PROTOBUF = "Scheduler/Protobuf";

  public static final String SEQUENTIAL_GROUP = "SequentialGroup";
  public static final String STATE_MACHINE = "StateMachine";
  public static final String SYS_ID = "SysId";

  // Trigger creation scopes
  public static final String TRIGGER_SCOPE_COMMAND = "Trigger/Scope/Command";
  public static final String TRIGGER_SCOPE_OPMODE = "Trigger/Scope/Opmode";
  public static final String TRIGGER_SCOPE_AUTONOMOUS = "Trigger/Scope/Autonomous";
  public static final String TRIGGER_SCOPE_TELEOP = "Trigger/Scope/Teleop";
  public static final String TRIGGER_SCOPE_UTILITY = "Trigger/Scope/Utility";
  public static final String TRIGGER_SCOPE_GLOBAL = "Trigger/Scope/Global";
  // Trigger binding scopes
  public static final String TRIGGER_BINDING_COMMAND = "Trigger/Binding/Command";
  public static final String TRIGGER_BINDING_OPMODE = "Trigger/Binding/Opmode";
  public static final String TRIGGER_BINDING_AUTONOMOUS = "Trigger/Binding/Autonomous";
  public static final String TRIGGER_BINDING_TELEOP = "Trigger/Binding/Teleop";
  public static final String TRIGGER_BINDING_UTILITY = "Trigger/Binding/Utility";
  public static final String TRIGGER_BINDING_GLOBAL = "Trigger/Binding/Global";
  // Trigger usage
  public static final String TRIGGER_ON_TRUE = "Trigger/OnTrue";
  public static final String TRIGGER_IF_TRUE = "Trigger/IfTrue";
  public static final String TRIGGER_ON_FALSE = "Trigger/OnFalse";
  public static final String TRIGGER_WHILE_TRUE = "Trigger/WhileTrue";
  public static final String TRIGGER_WHILE_FALSE = "Trigger/WhileFalse";
  public static final String TRIGGER_RETRY_WHILE_TRUE = "Trigger/RetryWhileTrue";
  public static final String TRIGGER_RETRY_WHILE_FALSE = "Trigger/RetryWhileFalse";
  public static final String TRIGGER_TOGGLE_ON_TRUE = "Trigger/ToggleOnTrue";
  public static final String TRIGGER_TOGGLE_ON_FALSE = "Trigger/ToggleOnFalse";
  public static final String TRIGGER_AND = "Trigger/And";
  public static final String TRIGGER_OR = "Trigger/Or";
  public static final String TRIGGER_NEGATE = "Trigger/Negate";
  public static final String TRIGGER_DEBOUNCE = "Trigger/Debounce";
  public static final String TRIGGER_RISING_EDGE = "Trigger/RisingEdge";
  public static final String TRIGGER_FALLING_EDGE = "Trigger/FallingEdge";
  public static final String TRIGGER_MULTI_PRESS = "Trigger/MultiPress";

  public static final String COMMAND_GAMEPAD = "CommandGamepad";
  public static final String COMMAND_JOYSTICK = "CommandJoystick";
  public static final String INTERNAL_BUTTON = "InternalButton";
  public static final String JOYSTICK_BUTTON = "JoystickButton";
  public static final String NETWORK_BUTTON = "NetworkButton";
  public static final String POV_BUTTON = "POVButton";
  public static final String ROBOT_MODE_TRIGGERS_AUTONOMOUS = "RobotModeTriggers/Autonomous";
  public static final String ROBOT_MODE_TRIGGERS_TELEOP = "RobotModeTriggers/Teleop";
  public static final String ROBOT_MODE_TRIGGERS_DISABLED = "RobotModeTriggers/Disabled";
  public static final String ROBOT_MODE_TRIGGERS_UTILITY = "RobotModeTriggers/Utility";
  public static final String ROBOT_MODE_TRIGGERS_ENABLED = "RobotModeTriggers/Enabled";
  public static final String TUNABLE_TRIGGERS_TUNED = "TunableTriggers/Tuned";

  public static final String COMMAND_DUALSENSE_CONTROLLER = "CommandDualSenseController";
  public static final String COMMAND_DUALSENSEEDGE_CONTROLLER = "CommandDualSenseEdgeController";
  public static final String COMMAND_DUALSHOCK4_CONTROLLER = "CommandDualShock4Controller";
  public static final String COMMAND_GAMECUBE_CONTROLLER = "CommandGameCubeController";
  public static final String COMMAND_LOGITECHF310_CONTROLLER = "CommandLogitechF310Controller";
  public static final String COMMAND_STEAM_CONTROLLER = "CommandSteamController";
  public static final String COMMAND_SWITCH2GC_CONTROLLER = "CommandSwitch2GCController";
  public static final String COMMAND_SWITCH2PRO_CONTROLLER = "CommandSwitch2ProController";
  public static final String COMMAND_SWITCHN64_CONTROLLER = "CommandSwitchN64Controller";
  public static final String COMMAND_SWITCHPRO_CONTROLLER = "CommandSwitchProController";
  public static final String COMMAND_XBOX_CONTROLLER = "CommandXboxController";

  private static final Set<String> s_reportedUncountables = new HashSet<>();
  private static final Map<String, Counter> s_counters = new HashMap<>();
  private static final Map<String, String> s_keys = new HashMap<>();
  private static final Function<String, Counter> NEW_COUNTER = _ -> new Counter();
  private static final Function<String, String> MAKE_PREFIX = key -> PREFIX + "/" + key;

  // TODO: Make this a value class with Valhalla
  private static final class Counter {
    int m_count;

    int increment() {
      return ++m_count;
    }
  }

  private Commandsv3UsageReporting() {}

  /**
   * For internal use. Resets all caches of recorded keys and counters. Actual usage reporting data
   * is not cleared.
   */
  public static void clear() {
    s_reportedUncountables.clear();
    s_counters.clear();
    s_keys.clear();
  }

  /** For internal use. Reports usage of the Command v3 framework. */
  public static void reportFramework() {
    if (!s_reportedUncountables.contains(PREFIX)) {
      UsageReporting.reportUsage(PREFIX, "");
      s_reportedUncountables.add(PREFIX);
    }
  }

  /**
   * For internal use. Reports usage of a specific feature or component within the Command v3
   * framework.
   *
   * @param key The unique identifier for the feature or component.
   */
  public static void reportUsage(@MaxLength(MAX_KEY_LENGTH) String key) {
    if (!s_reportedUncountables.contains(key)) {
      // Avoid string concatenation outside the condition to prevent unnecessary allocations
      // Note: if the key is too long, usage reporting will truncate it to MAX_KEY_LENGTH
      // characters.
      UsageReporting.reportUsage(PREFIX + "/" + key, "");
      s_reportedUncountables.add(key);
    }
  }

  /**
   * For internal use. Reports countable usage of a specific feature or component within the Command
   * v3 framework.
   *
   * @param key The unique identifier for the feature or component.
   */
  public static void reportCountable(@MaxLength(MAX_KEY_LENGTH) String key) {
    // Note: if the key is too long, usage reporting will truncate it to MAX_KEY_LENGTH characters.
    String reportingKey = s_keys.computeIfAbsent(key, MAKE_PREFIX);
    int count = s_counters.computeIfAbsent(key, NEW_COUNTER).increment();
    UsageReporting.reportUsage(reportingKey, Integer.toString(count));
  }
}
