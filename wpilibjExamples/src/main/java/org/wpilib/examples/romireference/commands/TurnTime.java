// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.romireference.commands;

import org.wpilib.command2.Command;
import org.wpilib.examples.romireference.subsystems.Drivetrain;

/*
 * Creates a new TurnTime command. This command will turn the robot at a desired
 * rotational velocity for a given duration.
 */
public class TurnTime extends Command {
  private final double duration;
  private final double rotationalVelocity;
  private final Drivetrain drive;
  private long startTime;

  /**
   * Creates a new TurnTime.
   *
   * @param velocity The rotational velocity at which the robot will turn. Negative is in reverse.
   * @param time How much time to turn in seconds
   * @param drive The drive subsystem on which this command will run
   */
  public TurnTime(double velocity, double time, Drivetrain drive) {
    rotationalVelocity = velocity;
    duration = time * 1000;
    this.drive = drive;
    addRequirements(drive);
  }

  // Called when the command is initially scheduled.
  @Override
  public void initialize() {
    startTime = System.currentTimeMillis();
    drive.arcadeDrive(0, 0);
  }

  // Called every time the scheduler runs while the command is scheduled.
  @Override
  public void execute() {
    drive.arcadeDrive(0, rotationalVelocity);
  }

  // Called once the command ends or is interrupted.
  @Override
  public void end(boolean interrupted) {
    drive.arcadeDrive(0, 0);
  }

  // Returns true when the command should end.
  @Override
  public boolean isFinished() {
    return (System.currentTimeMillis() - startTime) >= duration;
  }
}
