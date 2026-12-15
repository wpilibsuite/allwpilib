// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Robot.hpp"

#include "wpi/commands2/CommandScheduler.hpp"
#include "wpi/commands2/Commands.hpp"

Robot::Robot() {
  ConfigureBindings();
}

void Robot::ConfigureBindings() {
  drive.SetDefaultCommand(drive.ArcadeDriveCommand(
      [this] { return -driverController.GetLeftY(); },
      [this] { return -driverController.GetRightX(); }));

  // Using bumpers as a modifier and combining it with the buttons so that we
  // can have both sets of bindings at once
  (driverController.FaceDown() && driverController.RightBumper())
      .WhileTrue(drive.SysIdQuasistatic(wpi::cmd::sysid::Direction::FORWARD));
  (driverController.FaceRight() && driverController.RightBumper())
      .WhileTrue(drive.SysIdQuasistatic(wpi::cmd::sysid::Direction::REVERSE));
  (driverController.FaceLeft() && driverController.RightBumper())
      .WhileTrue(drive.SysIdDynamic(wpi::cmd::sysid::Direction::FORWARD));
  (driverController.FaceUp() && driverController.RightBumper())
      .WhileTrue(drive.SysIdDynamic(wpi::cmd::sysid::Direction::REVERSE));

  shooter.SetDefaultCommand(shooter.RunShooterCommand(
      [this] { return driverController.GetLeftTrigger(); }));

  (driverController.FaceDown() && driverController.LeftBumper())
      .WhileTrue(shooter.SysIdQuasistatic(wpi::cmd::sysid::Direction::FORWARD));
  (driverController.FaceRight() && driverController.LeftBumper())
      .WhileTrue(shooter.SysIdQuasistatic(wpi::cmd::sysid::Direction::REVERSE));
  (driverController.FaceLeft() && driverController.LeftBumper())
      .WhileTrue(shooter.SysIdDynamic(wpi::cmd::sysid::Direction::FORWARD));
  (driverController.FaceUp() && driverController.LeftBumper())
      .WhileTrue(shooter.SysIdDynamic(wpi::cmd::sysid::Direction::REVERSE));
}

void Robot::RobotPeriodic() {
  wpi::cmd::CommandScheduler::GetInstance().Run();
}

void Robot::DisabledStart() {}

void Robot::DisabledPeriodic() {}

void Robot::DisabledEnd() {}

void Robot::AutonomousStart() {
  autonomousCommand = drive.Run([] {});

  if (autonomousCommand) {
    wpi::cmd::CommandScheduler::GetInstance().Schedule(
        autonomousCommand.value());
  }
}

void Robot::AutonomousPeriodic() {}

void Robot::AutonomousEnd() {
  if (autonomousCommand) {
    autonomousCommand->Cancel();
  }
}

void Robot::TeleopStart() {}

void Robot::TeleopPeriodic() {}

void Robot::TeleopEnd() {}

void Robot::UtilityStart() {
  wpi::cmd::CommandScheduler::GetInstance().CancelAll();
}

void Robot::UtilityPeriodic() {}

void Robot::UtilityEnd() {}

#ifndef RUNNING_WPILIB_TESTS
int main() {
  return wpi::StartRobot<Robot>();
}
#endif
