// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.hatchbottraditional;

import org.wpilib.command2.Command;
import org.wpilib.command2.button.Trigger;
import org.wpilib.driverstation.DualShock4Controller;
import org.wpilib.examples.hatchbottraditional.Constants.AutoConstants;
import org.wpilib.examples.hatchbottraditional.Constants.OIConstants;
import org.wpilib.examples.hatchbottraditional.commands.ComplexAuto;
import org.wpilib.examples.hatchbottraditional.commands.DefaultDrive;
import org.wpilib.examples.hatchbottraditional.commands.DriveDistance;
import org.wpilib.examples.hatchbottraditional.commands.GrabHatch;
import org.wpilib.examples.hatchbottraditional.commands.HalveDriveVelocity;
import org.wpilib.examples.hatchbottraditional.commands.ReleaseHatch;
import org.wpilib.examples.hatchbottraditional.subsystems.DriveSubsystem;
import org.wpilib.examples.hatchbottraditional.subsystems.HatchSubsystem;
import org.wpilib.telemetry.Telemetry;
import org.wpilib.tunable.Selectable;
import org.wpilib.tunable.Tunables;

/**
 * This class is where the bulk of the robot should be declared. Since Command-based is a
 * "declarative" paradigm, very little robot logic should actually be handled in the {@link Robot}
 * periodic methods (other than the scheduler calls). Instead, the structure of the robot (including
 * subsystems, commands, and button mappings) should be declared here.
 */
public class RobotContainer {
  // The robot's subsystems
  private final DriveSubsystem robotDrive = new DriveSubsystem();
  private final HatchSubsystem hatchSubsystem = new HatchSubsystem();

  // The autonomous routines

  // A simple auto routine that drives forward a specified distance, and then stops.
  private final Command simpleAuto =
      new DriveDistance(
          AutoConstants.AUTO_DRIVE_DISTANCE_INCHES, AutoConstants.AUTO_DRIVE_VELOCITY, robotDrive);

  // A complex auto routine that drives forward, drops a hatch, and then drives backward.
  private final Command complexAuto = new ComplexAuto(robotDrive, hatchSubsystem);

  // A chooser for autonomous commands
  private final Selectable<Command> chooser = new Selectable<>();

  // The driver's controller
  DualShock4Controller driverController =
      new DualShock4Controller(OIConstants.DRIVER_CONTROLLER_PORT);

  /** The container for the robot. Contains subsystems, OI devices, and commands. */
  public RobotContainer() {
    // Configure the button bindings
    configureButtonBindings();

    // Configure default commands
    // Set the default drive command to split-stick arcade drive
    robotDrive.setDefaultCommand(
        // A split-stick arcade command, with forward/backward controlled by the left
        // hand, and turning controlled by the right.
        new DefaultDrive(
            robotDrive, () -> -driverController.getLeftY(), () -> -driverController.getRightX()));

    // Add commands to the autonomous command chooser
    chooser.addDefault("Simple Auto", simpleAuto);
    chooser.add("Complex Auto", complexAuto);

    // Put the chooser on the dashboard
    Tunables.publish("Autonomous", chooser);
  }

  /**
   * Use this method to define your button->command mappings. Buttons can be created by using the
   * button state methods on a {@link DualShock4Controller}.
   */
  private void configureButtonBindings() {
    // Grab the hatch when the Cross button is pressed.
    new Trigger(() -> driverController.getCrossButton()).onTrue(new GrabHatch(hatchSubsystem));
    // Release the hatch when the Circle button is pressed.
    new Trigger(() -> driverController.getCircleButton()).onTrue(new ReleaseHatch(hatchSubsystem));
    // While holding R1, drive at half velocity
    new Trigger(() -> driverController.getR1Button()).whileTrue(new HalveDriveVelocity(robotDrive));
  }

  /**
   * Use this to pass the autonomous command to the main {@link Robot} class.
   *
   * @return the command to run in autonomous
   */
  public Command getAutonomousCommand() {
    return chooser.getSelected();
  }

  /** Update telemetry. */
  public void updateTelemetry() {
    Telemetry.log("Drivetrain", robotDrive);
    Telemetry.log("HatchSubsystem", hatchSubsystem);
  }
}
