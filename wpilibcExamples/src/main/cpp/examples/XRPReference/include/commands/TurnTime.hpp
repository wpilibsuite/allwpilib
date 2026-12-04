// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "subsystems/Drivetrain.hpp"
#include "wpi/commands2/Command.hpp"
#include "wpi/commands2/CommandHelper.hpp"
#include "wpi/system/Timer.hpp"
#include "wpi/units/time.hpp"

class TurnTime : public wpi::cmd::CommandHelper<wpi::cmd::Command, TurnTime> {
 public:
  /**
   * Creates a new TurnTime.
   *
   * @param velocity The velocity at which the robot will turn. Negative turns
   *     the opposite direction.
   * @param time How much time to turn
   * @param drive The drive subsystem on which this command will run
   */
  TurnTime(double velocity, wpi::units::second_t time, Drivetrain* drive)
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
