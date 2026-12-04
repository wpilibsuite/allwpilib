// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "Constants.hpp"
#include "commands/AutonomousDistance.hpp"
#include "commands/AutonomousTime.hpp"
#include "subsystems/Arm.hpp"
#include "subsystems/Drivetrain.hpp"
#include "wpi/commands2/Command.hpp"
#include "wpi/commands2/CommandPtr.hpp"
#include "wpi/commands2/button/Trigger.hpp"
#include "wpi/driverstation/Joystick.hpp"
#include "wpi/tunables/Selectable.hpp"
#include "wpi/xrp/XRPOnBoardIO.hpp"

/**
 * This class is where the bulk of the robot should be declared.  Since
 * Command-based is a "declarative" paradigm, very little robot logic should
 * actually be handled in the {@link Robot} periodic methods (other than the
 * scheduler calls).  Instead, the structure of the robot (including subsystems,
 * commands, and button mappings) should be declared here.
 */
class RobotContainer {
 public:
  RobotContainer();
  wpi::cmd::Command* GetAutonomousCommand();

 private:
  // Assumes a gamepad plugged into channel 0
  wpi::Joystick controller{0};
  wpi::tunables::Selectable<wpi::cmd::Command*> chooser;

  // The robot's subsystems
  Drivetrain drive;
  Arm arm;
  wpi::xrp::XRPOnBoardIO onboardIO;

  // Example button
  wpi::cmd::Trigger userButton{
      [this] { return onboardIO.GetUserButtonPressed(); }};

  // Autonomous commands.
  AutonomousDistance autoDistance{&drive};
  AutonomousTime autoTime{&drive};

  void ConfigureButtonBindings();
};
