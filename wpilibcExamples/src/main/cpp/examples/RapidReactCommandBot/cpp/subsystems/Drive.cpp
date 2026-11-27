// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "subsystems/Drive.hpp"

#include <numbers>
#include <utility>

#include "wpi/commands2/Commands.hpp"
#include "wpi/framework/TimedRobot.hpp"
#include "wpi/system/RobotController.hpp"

Drive::Drive() {
  leftLeader.AddFollower(leftFollower);
  rightLeader.AddFollower(rightFollower);

  // We need to invert one side of the drivetrain so that positive voltages
  // result in both sides moving forward. Depending on how your robot's
  // gearbox is constructed, you might have to invert the left side instead.
  rightLeader.SetInverted(true);

  // Sets the distance per pulse for the encoders
  leftEncoder.SetDistancePerPulse(DriveConstants::ENCODER_DISTANCE_PER_PULSE);
  rightEncoder.SetDistancePerPulse(DriveConstants::ENCODER_DISTANCE_PER_PULSE);

  // Set the controller to be continuous (because it is an angle controller)
  controller.EnableContinuousInput(-std::numbers::pi, std::numbers::pi);
  // Set the controller tolerance - the delta tolerance ensures the robot is
  // stationary at the setpoint before it is considered as having reached the
  // reference
  controller.SetTolerance(
      wpi::units::radian_t{DriveConstants::TURN_TOLERANCE}.value(),
      wpi::units::radians_per_second_t{DriveConstants::TURN_RATE_TOLERANCE}
          .value());
}

wpi::cmd::CommandPtr Drive::ArcadeDriveCommand(std::function<double()> fwd,
                                               std::function<double()> rot) {
  return Run([this, fwd = std::move(fwd), rot = std::move(rot)] {
           drive.ArcadeDrive(fwd(), rot());
         })
      .WithName("ArcadeDrive");
}

wpi::cmd::CommandPtr Drive::DriveDistanceCommand(wpi::units::meter_t distance,
                                                 double velocity) {
  return RunOnce([this] {
           // Reset encoders at the start of the command
           leftEncoder.Reset();
           rightEncoder.Reset();
         })
      // Drive forward at specified velocity
      .AndThen(Run([this, velocity] { drive.ArcadeDrive(velocity, 0.0); }))
      .Until([this, distance] {
        return wpi::units::math::max(
                   wpi::units::meter_t(leftEncoder.GetDistance()),
                   wpi::units::meter_t(rightEncoder.GetDistance())) >= distance;
      })
      // Stop the drive when the command ends
      .FinallyDo([this](bool interrupted) { drive.ArcadeDrive(0.0, 0.0); });
}

wpi::cmd::CommandPtr Drive::TurnToAngleCommand(wpi::units::degree_t angle) {
  const wpi::math::Rotation2dTrapezoidProfile::State goal{angle, 0_rad_per_s};

  return StartRun(
             [this] {
               // Start the motion profile from the robot's current heading
               controller.Reset();
               turnSetpoint = {imu.GetRotation2d(), 0_rad_per_s};
             },
             [this, goal] {
               // Advance the setpoint one step along a motion profile toward
               // the goal. The profile turns whichever way around reaches the
               // goal soonest.
               auto sample = wpi::math::Rotation2dTrapezoidProfile::Generate(
                                 turnConstraints, turnSetpoint, goal)
                                 .SampleAt(wpi::TimedRobot::DEFAULT_PERIOD);
               turnSetpoint = {sample.position, sample.velocity};

               drive.ArcadeDrive(
                   0, controller.Calculate(
                          imu.GetRotation2d().Radians().value(),
                          turnSetpoint.position.Radians().value()) +
                          // Divide feedforward voltage by battery voltage to
                          // normalize it to [-1, 1]
                          feedforward.Calculate(turnSetpoint.velocity) /
                              wpi::RobotController::GetBatteryVoltage());
             })
      // The turn is done once the profile has reached the goal and the robot
      // has settled there
      .Until([this, goal] {
        return turnSetpoint == goal && controller.AtSetpoint();
      })
      .FinallyDo([this] { drive.ArcadeDrive(0, 0); });
}
