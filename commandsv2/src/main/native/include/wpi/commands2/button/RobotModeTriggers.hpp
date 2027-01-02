// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/commands2/button/Trigger.hpp"

namespace wpi::cmd {

/**
 * A class containing static Trigger factories that are true while the robot is
 * in a given mode.
 */
class RobotModeTriggers {
 public:
  RobotModeTriggers() = delete;

  /**
   * Returns a trigger that is true when the robot is enabled in autonomous
   * mode.
   *
   * @return A trigger that is true when the robot is enabled in autonomous
   * mode.
   */
  static Trigger Autonomous();

  /**
   * Returns a trigger that is true when the robot is enabled in teleop mode.
   *
   * @return A trigger that is true when the robot is enabled in teleop mode.
   */
  static Trigger Teleop();

  /**
   * Returns a trigger that is true when the robot is disabled.
   *
   * @return A trigger that is true when the robot is disabled.
   */
  static Trigger Disabled();

  /**
   * Returns a trigger that is true when the robot is enabled in utility mode.
   *
   * @return A trigger that is true when the robot is enabled in utility mode.
   */
  static Trigger Utility();
};

}  // namespace wpi::cmd
