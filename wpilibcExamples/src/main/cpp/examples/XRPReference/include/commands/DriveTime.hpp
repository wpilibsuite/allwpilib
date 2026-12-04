// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "subsystems/Drivetrain.hpp"
#include "wpi/commands2/Command.hpp"
#include "wpi/commands2/CommandHelper.hpp"
#include "wpi/system/Timer.hpp"
#include "wpi/units/time.hpp"

class DriveTime : public wpi::cmd::CommandHelper<wpi::cmd::Command, DriveTime> {
 public:
  /**
   * Creates a new DriveTime. This command will drive your robot at a desired
   * velocity for a desired time.
   *
   * @param velocity The velocity at which the robot will drive. Negative is in
   *     reverse.
   * @param time How much time to drive
   * @param drive The drivetrain subsystem on which this command will run
   */
  DriveTime(double velocity, wpi::units::second_t time, Drivetrain* drive)
      : velocity(velocity), duration(time), drive(drive) {
    AddRequirements(drive);
  }

  void Initialize() override;
  void Execute() override;
  void End(bool interrupted) override;
  bool IsFinished() override;

 private:
  double velocity;
  wpi::units::second_t duration;
  Drivetrain* drive;
  wpi::Timer timer;
};
