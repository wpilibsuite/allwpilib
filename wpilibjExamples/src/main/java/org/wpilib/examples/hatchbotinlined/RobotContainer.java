// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.hatchbotinlined;

import org.wpilib.command2.Command;
import org.wpilib.command2.Commands;
import org.wpilib.command2.button.CommandDualShock4Controller;
import org.wpilib.examples.hatchbotinlined.Constants.OIConstants;
import org.wpilib.examples.hatchbotinlined.commands.Autos;
import org.wpilib.examples.hatchbotinlined.subsystems.DriveSubsystem;
import org.wpilib.examples.hatchbotinlined.subsystems.HatchSubsystem;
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

  // Retained command handles

  // The autonomous routines
  // A simple auto routine that drives forward a specified distance, and then stops.
  private final Command simpleAuto = Autos.simpleAuto(robotDrive);
  // A complex auto routine that drives forward, drops a hatch, and then drives backward.
  private final Command complexAuto = Autos.complexAuto(robotDrive, hatchSubsystem);

  // A chooser for autonomous commands
  private final Selectable<Command> chooser = new Selectable<>();

  // The driver's controller
  CommandDualShock4Controller driverController =
      new CommandDualShock4Controller(OIConstants.DRIVER_CONTROLLER_PORT);

  /** The container for the robot. Contains subsystems, OI devices, and commands. */
  public RobotContainer() {
    // Configure the button bindings
    configureButtonBindings();

    // Configure default commands
    // Set the default drive command to split-stick arcade drive
    robotDrive.setDefaultCommand(
        // A split-stick arcade command, with forward/backward controlled by the left
        // hand, and turning controlled by the right.
        Commands.run(
            () ->
                robotDrive.arcadeDrive(-driverController.getLeftY(), -driverController.getRightX()),
            robotDrive));

    // Add commands to the autonomous command chooser
    chooser.addDefault("Simple Auto", simpleAuto);
    chooser.add("Complex Auto", complexAuto);

    // Put the chooser on the dashboard
    Tunables.publish("Autonomous", chooser);
  }

  /** Update telemetry. */
  public void updateTelemetry() {
    // Put subsystems to telemetry.
    Telemetry.log("Drivetrain", robotDrive);
    Telemetry.log("HatchSubsystem", hatchSubsystem);
  }

  /**
   * Use this method to define your button->command mappings. Buttons can be created by using the
   * button factories on {@link CommandDualShock4Controller}.
   */
  private void configureButtonBindings() {
    // Grab the hatch when the Circle button is pressed.
    driverController.circle().onTrue(hatchSubsystem.grabHatchCommand());
    // Release the hatch when the Square button is pressed.
    driverController.square().onTrue(hatchSubsystem.releaseHatchCommand());
    // While holding R1, drive at half velocity
    driverController
        .R1()
        .onTrue(Commands.runOnce(() -> robotDrive.setMaxOutput(0.5)))
        .onFalse(Commands.runOnce(() -> robotDrive.setMaxOutput(1)));
  }

  /**
   * Use this to pass the autonomous command to the main {@link Robot} class.
   *
   * @return the command to run in autonomous
   */
  public Command getAutonomousCommand() {
    return chooser.getSelected();
  }
}
