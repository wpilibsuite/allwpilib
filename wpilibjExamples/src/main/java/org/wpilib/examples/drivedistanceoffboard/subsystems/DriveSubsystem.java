// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.drivedistanceoffboard.subsystems;

import org.wpilib.command2.Command;
import org.wpilib.command2.SubsystemBase;
import org.wpilib.drive.DifferentialDrive;
import org.wpilib.examples.drivedistanceoffboard.Constants.DriveConstants;
import org.wpilib.examples.drivedistanceoffboard.ExampleSmartMotorController;
import org.wpilib.math.controller.SimpleMotorFeedforward;
import org.wpilib.math.trajectory.TrapezoidProfile;
import org.wpilib.math.trajectory.TrapezoidProfile.State;
import org.wpilib.math.trajectory.TrapezoidProfileSample;
import org.wpilib.system.RobotController;
import org.wpilib.system.Timer;

public class DriveSubsystem extends SubsystemBase {
  // The motors on the left side of the drive.
  private final ExampleSmartMotorController leftLeader =
      new ExampleSmartMotorController(DriveConstants.LEFT_MOTOR1_PORT);

  private final ExampleSmartMotorController leftFollower =
      new ExampleSmartMotorController(DriveConstants.LEFT_MOTOR2_PORT);

  // The motors on the right side of the drive.
  private final ExampleSmartMotorController rightLeader =
      new ExampleSmartMotorController(DriveConstants.RIGHT_MOTOR1_PORT);

  private final ExampleSmartMotorController rightFollower =
      new ExampleSmartMotorController(DriveConstants.RIGHT_MOTOR2_PORT);

  // The feedforward controller.
  private final SimpleMotorFeedforward feedforward =
      new SimpleMotorFeedforward(DriveConstants.ks, DriveConstants.kv, DriveConstants.ka);

  // The robot's drive
  private final DifferentialDrive drive =
      new DifferentialDrive(leftLeader::setThrottle, rightLeader::setThrottle);

  // The trapezoid profile constraints
  private final TrapezoidProfile.Constraints constraints =
      new TrapezoidProfile.Constraints(
          DriveConstants.MAX_VELOCITY, DriveConstants.MAX_ACCELERATION);

  // The trapezoid profiles for each side of the drive
  private TrapezoidProfile leftProfile =
      TrapezoidProfile.generate(constraints, new State(), new State());
  private TrapezoidProfile rightProfile =
      TrapezoidProfile.generate(constraints, new State(), new State());

  // The timer
  private final Timer timer = new Timer();

  /** Creates a new DriveSubsystem. */
  public DriveSubsystem() {
    // We need to invert one side of the drivetrain so that positive voltages
    // result in both sides moving forward. Depending on how your robot's
    // gearbox is constructed, you might have to invert the left side instead.
    rightLeader.setInverted(true);

    leftFollower.follow(leftLeader);
    rightFollower.follow(rightLeader);

    leftLeader.setPID(DriveConstants.kp, 0, 0);
    rightLeader.setPID(DriveConstants.kp, 0, 0);
  }

  /**
   * Drives the robot using arcade controls.
   *
   * @param fwd the commanded forward movement
   * @param rot the commanded rotation
   */
  public void arcadeDrive(double fwd, double rot) {
    drive.arcadeDrive(fwd, rot);
  }

  /**
   * Attempts to follow the given drive samples using offboard PID.
   *
   * @param currentLeft The current left wheel sample.
   * @param currentRight The current right wheel sample.
   * @param nextLeft The next left wheel sample.
   * @param nextRight The next right wheel sample.
   */
  public void setDriveStates(
      TrapezoidProfileSample currentLeft,
      TrapezoidProfileSample currentRight,
      TrapezoidProfileSample nextLeft,
      TrapezoidProfileSample nextRight) {
    // Feedforward is divided by battery voltage to normalize it to [-1, 1]
    leftLeader.setSetpoint(
        ExampleSmartMotorController.PIDMode.POSITION,
        currentLeft.position,
        feedforward.calculate(currentLeft.velocity, nextLeft.velocity)
            / RobotController.getBatteryVoltage());
    rightLeader.setSetpoint(
        ExampleSmartMotorController.PIDMode.POSITION,
        currentRight.position,
        feedforward.calculate(currentRight.velocity, nextRight.velocity)
            / RobotController.getBatteryVoltage());
  }

  /**
   * Returns the left encoder distance.
   *
   * @return the left encoder distance
   */
  public double getLeftEncoderDistance() {
    return leftLeader.getEncoderDistance();
  }

  /**
   * Returns the right encoder distance.
   *
   * @return the right encoder distance
   */
  public double getRightEncoderDistance() {
    return rightLeader.getEncoderDistance();
  }

  /** Resets the drive encoders. */
  public void resetEncoders() {
    leftLeader.resetEncoder();
    rightLeader.resetEncoder();
  }

  /**
   * Sets the max output of the drive. Useful for scaling the drive to drive more slowly.
   *
   * @param maxOutput the maximum output to which the drive will be constrained
   */
  public void setMaxOutput(double maxOutput) {
    drive.setMaxOutput(maxOutput);
  }

  /**
   * Creates a command to drive forward a specified distance using a motion profile.
   *
   * @param distance The distance to drive forward.
   * @return A command.
   */
  public Command profiledDriveDistance(double distance) {
    return startRun(
            () -> {
              // Restart timer so profile setpoints start at the beginning
              timer.restart();
              resetEncoders();
              // Both encoders start at zero, so they can share a profile
              leftProfile =
                  TrapezoidProfile.generate(constraints, new State(), new State(distance, 0));
            },
            () -> {
              // Current state never changes, so we need to use a timer to get the setpoints we need
              // to be at
              var currentTime = timer.get();
              var currentSetpoint = leftProfile.sampleAt(currentTime);
              var nextSetpoint = leftProfile.sampleAt(currentTime + DriveConstants.DT);
              setDriveStates(currentSetpoint, currentSetpoint, nextSetpoint, nextSetpoint);
            })
        .until(() -> timer.get() >= leftProfile.duration());
  }

  private double initialLeftDistance;
  private double initialRightDistance;

  /**
   * Creates a command to drive forward a specified distance using a motion profile without
   * resetting the encoders.
   *
   * @param distance The distance to drive forward.
   * @return A command.
   */
  public Command dynamicProfiledDriveDistance(double distance) {
    return startRun(
            () -> {
              // Restart timer so profile setpoints start at the beginning
              timer.restart();
              // Store distance so we know the target distance for each encoder
              initialLeftDistance = getLeftEncoderDistance();
              initialRightDistance = getRightEncoderDistance();
              leftProfile =
                  TrapezoidProfile.generate(
                      constraints,
                      new State(initialLeftDistance, 0),
                      new State(initialLeftDistance + distance, 0));
              rightProfile =
                  TrapezoidProfile.generate(
                      constraints,
                      new State(initialRightDistance, 0),
                      new State(initialRightDistance + distance, 0));
            },
            () -> {
              // Current state never changes for the duration of the command, so we need to use a
              // timer to get the setpoints we need to be at
              var currentTime = timer.get();
              var currentLeftSetpoint = leftProfile.sampleAt(currentTime);
              var currentRightSetpoint = rightProfile.sampleAt(currentTime);
              var nextLeftSetpoint = leftProfile.sampleAt(currentTime + DriveConstants.DT);
              var nextRightSetpoint = rightProfile.sampleAt(currentTime + DriveConstants.DT);
              setDriveStates(
                  currentLeftSetpoint, currentRightSetpoint, nextLeftSetpoint, nextRightSetpoint);
            })
        .until(
            () -> timer.get() >= leftProfile.duration() && timer.get() >= rightProfile.duration());
  }
}
