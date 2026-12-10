// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "commands/Autos.hpp"

#include "Constants.hpp"
#include "wpi/commands2/Commands.hpp"
#include "wpi/commands2/FunctionalCommand.hpp"

using namespace AutoConstants;

wpi::cmd::CommandPtr autos::SimpleAuto(DriveSubsystem* drive) {
  return wpi::cmd::FunctionalCommand(
             // Reset encoders on command start
             [drive] { drive->ResetEncoders(); },
             // Drive forward while the command is executing
             [drive] {
               drive->ArcadeDrive(AutoConstants::AUTO_DRIVE_VELOCITY, 0);
             },
             // Stop driving at the end of the command
             [drive](bool interrupted) { drive->ArcadeDrive(0, 0); },
             // End the command when the robot's driven distance exceeds the
             // desired value
             [drive] {
               return drive->GetAverageEncoderDistance() >=
                      AutoConstants::AUTO_DRIVE_DISTANCE_INCHES;
             },
             // Requires the drive subsystem
             {drive})
      .ToPtr();
}

wpi::cmd::CommandPtr autos::ComplexAuto(DriveSubsystem* drive,
                                        HatchSubsystem* hatch) {
  return wpi::cmd::Sequence(
      // Drive forward the specified distance
      wpi::cmd::FunctionalCommand(
          // Reset encoders on command start
          [drive] { drive->ResetEncoders(); },
          // Drive forward while the command is executing
          [drive] { drive->ArcadeDrive(AUTO_DRIVE_VELOCITY, 0); },
          // Stop driving at the end of the command
          [drive](bool interrupted) { drive->ArcadeDrive(0, 0); },
          // End the command when the robot's driven distance exceeds the
          // desired value
          [drive] {
            return drive->GetAverageEncoderDistance() >=
                   AUTO_DRIVE_DISTANCE_INCHES;
          },
          // Requires the drive subsystem
          {drive})
          .ToPtr(),
      // Release the hatch
      hatch->ReleaseHatchCommand(),
      // Drive backward the specified distance
      // Drive forward the specified distance
      wpi::cmd::FunctionalCommand(
          // Reset encoders on command start
          [drive] { drive->ResetEncoders(); },
          // Drive backward while the command is executing
          [drive] { drive->ArcadeDrive(-AUTO_DRIVE_VELOCITY, 0); },
          // Stop driving at the end of the command
          [drive](bool interrupted) { drive->ArcadeDrive(0, 0); },
          // End the command when the robot's driven distance exceeds the
          // desired value
          [drive] {
            return drive->GetAverageEncoderDistance() <=
                   -AUTO_BACKUP_DISTANCE_INCHES;
          },
          // Requires the drive subsystem
          {drive})
          .ToPtr());
}
