// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <optional>

#include "Constants.hpp"
#include "subsystems/Drive.hpp"
#include "subsystems/Shooter.hpp"
#include "wpi/commands2/CommandPtr.hpp"
#include "wpi/commands2/button/CommandGamepad.hpp"
#include "wpi/framework/TimedRobot.hpp"

class Robot : public wpi::TimedRobot {
 public:
  Robot();
  void RobotPeriodic() override;
  void DisabledStart() override;
  void DisabledPeriodic() override;
  void DisabledEnd() override;
  void AutonomousStart() override;
  void AutonomousPeriodic() override;
  void AutonomousEnd() override;
  void TeleopStart() override;
  void TeleopPeriodic() override;
  void TeleopEnd() override;
  void UtilityStart() override;
  void UtilityPeriodic() override;
  void UtilityEnd() override;

 private:
  void ConfigureBindings();
  std::optional<wpi::cmd::CommandPtr> autonomousCommand;

  wpi::cmd::CommandGamepad driverController{
      constants::oi::DRIVER_CONTROLLER_PORT};
  Drive drive;
  Shooter shooter;
};
