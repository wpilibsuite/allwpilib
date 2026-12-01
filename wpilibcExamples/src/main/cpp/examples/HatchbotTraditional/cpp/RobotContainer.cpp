// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "RobotContainer.hpp"

#include "commands/DefaultDrive.hpp"
#include "commands/GrabHatch.hpp"
#include "commands/HalveDriveVelocity.hpp"
#include "commands/ReleaseHatch.hpp"
#include "wpi/commands2/button/Trigger.hpp"
#include "wpi/telemetry/Telemetry.hpp"
#include "wpi/tunables/Tunables.hpp"

RobotContainer::RobotContainer() {
  // Initialize all of your commands and subsystems here

  // Add commands to the autonomous command chooser
  chooser.AddDefault("Simple Auto", &simpleAuto);
  chooser.Add("Complex Auto", &complexAuto);

  // Put the chooser on the dashboard
  wpi::tunables::Publish("Autonomous", chooser);

  // Configure the button bindings
  ConfigureButtonBindings();

  // Set up default drive command
  drive.SetDefaultCommand(DefaultDrive(
      &drive, [this] { return -driverController.GetLeftY(); },
      [this] { return -driverController.GetRightX(); }));
}

void RobotContainer::ConfigureButtonBindings() {
  // Configure your button bindings here

  // NOTE: since we're binding a CommandPtr, command ownership here is moved to
  // the scheduler thus, no memory leaks!

  // Grab the hatch when the Cross button is pressed.
  wpi::cmd::Trigger([this] {
    return driverController.GetCrossButton();
  }).OnTrue(GrabHatch(&hatch).ToPtr());
  // Release the hatch when the Circle button is pressed.
  wpi::cmd::Trigger([this] {
    return driverController.GetCircleButton();
  }).OnTrue(ReleaseHatch(&hatch).ToPtr());
  // While holding R1, drive at half velocity
  wpi::cmd::Trigger([this] {
    return driverController.GetR1Button();
  }).WhileTrue(HalveDriveVelocity(&drive).ToPtr());
}

wpi::cmd::Command* RobotContainer::GetAutonomousCommand() {
  // Runs the chosen command in autonomous
  return chooser.GetSelected();
}

void RobotContainer::UpdateTelemetry() const {
  // Put subsystems to dashboard.
  wpi::telemetry::Log("Drivetrain", drive);
  wpi::telemetry::Log("HatchSubsystem", hatch);
}
