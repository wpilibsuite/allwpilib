// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.button;

import org.wpilib.command3.Trigger;
import org.wpilib.command3.internal.Commandsv3UsageReporting;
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
    Commandsv3UsageReporting.reportUsage("RobotModeTriggers/Autonomous");
    return new Trigger(RobotState::isAutonomousEnabled);
  }

  /**
   * Returns a trigger that is true when the robot is enabled in teleop mode.
   *
   * @return A trigger that is true when the robot is enabled in teleop mode.
   */
  public static Trigger teleop() {
    Commandsv3UsageReporting.reportUsage("RobotModeTriggers/Teleop");
    return new Trigger(RobotState::isTeleopEnabled);
  }

  /**
   * Returns a trigger that is true when the robot is disabled.
   *
   * @return A trigger that is true when the robot is disabled.
   */
  public static Trigger disabled() {
    Commandsv3UsageReporting.reportUsage("RobotModeTriggers/Disabled");
    return new Trigger(RobotState::isDisabled);
  }

  /**
   * Returns a trigger that is true when the robot is enabled in utility mode.
   *
   * @return A trigger that is true when the robot is enabled in utility mode.
   */
  public static Trigger utility() {
    Commandsv3UsageReporting.reportUsage("RobotModeTriggers/Utility");
    return new Trigger(RobotState::isUtilityEnabled);
  }

  /**
   * Returns a trigger that is true when the robot is enabled.
   *
   * @return A trigger that is true when the robot is enabled.
   */
  public static Trigger enabled() {
    Commandsv3UsageReporting.reportUsage("RobotModeTriggers/Enabled");
    return new Trigger(RobotState::isEnabled);
  }
}
