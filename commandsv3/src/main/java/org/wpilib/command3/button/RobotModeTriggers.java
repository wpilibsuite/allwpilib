// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.button;

import static org.wpilib.command3.internal.Commandsv3UsageReporting.ROBOT_MODE_TRIGGERS_AUTONOMOUS;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.ROBOT_MODE_TRIGGERS_DISABLED;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.ROBOT_MODE_TRIGGERS_ENABLED;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.ROBOT_MODE_TRIGGERS_TELEOP;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.ROBOT_MODE_TRIGGERS_UTILITY;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.reportUsage;

import org.wpilib.command3.Trigger;
import org.wpilib.driverstation.RobotState;

/**
 * A class containing static {@link Trigger} factories for running callbacks when the robot mode
 * changes.
 */
public final class RobotModeTriggers {
  // Utility class
  private RobotModeTriggers() {}

  /**
   * Returns a trigger that is true when the robot is enabled in autonomous mode.
   *
   * @return A trigger that is true when the robot is enabled in autonomous mode.
   */
  public static Trigger autonomous() {
    reportUsage(ROBOT_MODE_TRIGGERS_AUTONOMOUS);
    return new Trigger(RobotState::isAutonomousEnabled);
  }

  /**
   * Returns a trigger that is true when the robot is enabled in teleop mode.
   *
   * @return A trigger that is true when the robot is enabled in teleop mode.
   */
  public static Trigger teleop() {
    reportUsage(ROBOT_MODE_TRIGGERS_TELEOP);
    return new Trigger(RobotState::isTeleopEnabled);
  }

  /**
   * Returns a trigger that is true when the robot is disabled.
   *
   * @return A trigger that is true when the robot is disabled.
   */
  public static Trigger disabled() {
    reportUsage(ROBOT_MODE_TRIGGERS_DISABLED);
    return new Trigger(RobotState::isDisabled);
  }

  /**
   * Returns a trigger that is true when the robot is enabled in utility mode.
   *
   * @return A trigger that is true when the robot is enabled in utility mode.
   */
  public static Trigger utility() {
    reportUsage(ROBOT_MODE_TRIGGERS_UTILITY);
    return new Trigger(RobotState::isUtilityEnabled);
  }

  /**
   * Returns a trigger that is true when the robot is enabled.
   *
   * @return A trigger that is true when the robot is enabled.
   */
  public static Trigger enabled() {
    reportUsage(ROBOT_MODE_TRIGGERS_ENABLED);
    return new Trigger(RobotState::isEnabled);
  }
}
