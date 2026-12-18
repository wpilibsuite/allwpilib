// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.swervedriveposeestimator;

import org.wpilib.drivers.motor.PWMSparkMax;
import org.wpilib.framework.TimedRobot;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.math.controller.PIDController;
import org.wpilib.math.controller.SimpleMotorFeedforward;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.kinematics.SwerveModulePosition;
import org.wpilib.math.kinematics.SwerveModuleVelocity;
import org.wpilib.math.trajectory.Rotation2dTrapezoidProfile;
import org.wpilib.math.trajectory.TrapezoidProfile;

public class SwerveModule {
  private static final double WHEEL_RADIUS = 0.0508;
  private static final int ENCODER_RESOLUTION = 4096;

  private static final double MODULE_MAX_ANGULAR_VELOCITY = Drivetrain.MAX_ANGULAR_VELOCITY;
  private static final double MODULE_MAX_ANGULAR_ACCELERATION =
      2 * Math.PI; // radians per second squared

  private final PWMSparkMax driveMotor;
  private final PWMSparkMax turningMotor;

  private final QuadratureEncoder driveEncoder;
  private final QuadratureEncoder turningEncoder;

  // Gains are for example purposes only - must be determined for your own robot!
  private final PIDController drivePIDController = new PIDController(1, 0, 0);

  // Gains are for example purposes only - must be determined for your own robot!
  private final PIDController turningPIDController = new PIDController(1, 0, 0);

  // Limits on how fast the module turns. The turning setpoint follows a motion profile within these
  // limits instead of jumping straight to the desired angle.
  private final TrapezoidProfile.Constraints turningConstraints =
      new TrapezoidProfile.Constraints(
          MODULE_MAX_ANGULAR_VELOCITY, MODULE_MAX_ANGULAR_ACCELERATION);

  // The turning motion profile's current setpoint
  private Rotation2dTrapezoidProfile.State turningSetpoint = new Rotation2dTrapezoidProfile.State();

  // Gains are for example purposes only - must be determined for your own robot!
  private final SimpleMotorFeedforward driveFeedforward = new SimpleMotorFeedforward(1, 3);
  private final SimpleMotorFeedforward turnFeedforward = new SimpleMotorFeedforward(1, 0.5);

  /**
   * Constructs a SwerveModule with a drive motor, turning motor, drive encoder and turning encoder.
   *
   * @param driveMotorChannel PWM output for the drive motor.
   * @param turningMotorChannel PWM output for the turning motor.
   * @param driveEncoderChannelA DIO input for the drive encoder channel A
   * @param driveEncoderChannelB DIO input for the drive encoder channel B
   * @param turningEncoderChannelA DIO input for the turning encoder channel A
   * @param turningEncoderChannelB DIO input for the turning encoder channel B
   */
  public SwerveModule(
      int driveMotorChannel,
      int turningMotorChannel,
      int driveEncoderChannelA,
      int driveEncoderChannelB,
      int turningEncoderChannelA,
      int turningEncoderChannelB) {
    driveMotor = new PWMSparkMax(driveMotorChannel);
    turningMotor = new PWMSparkMax(turningMotorChannel);

    driveEncoder = new QuadratureEncoder(driveEncoderChannelA, driveEncoderChannelB);
    turningEncoder = new QuadratureEncoder(turningEncoderChannelA, turningEncoderChannelB);

    // Set the distance per pulse for the drive encoder. We can simply use the
    // distance traveled for one rotation of the wheel divided by the encoder
    // resolution.
    driveEncoder.setDistancePerPulse(2 * Math.PI * WHEEL_RADIUS / ENCODER_RESOLUTION);

    // Set the distance (in this case, angle) in radians per pulse for the turning encoder.
    // This is the the angle through an entire rotation (2 * pi) divided by the
    // encoder resolution.
    turningEncoder.setDistancePerPulse(2 * Math.PI / ENCODER_RESOLUTION);

    // Limit the PID Controller's input range between -pi and pi and set the input
    // to be continuous.
    turningPIDController.enableContinuousInput(-Math.PI, Math.PI);
  }

  /**
   * Returns the current state of the module.
   *
   * @return The current state of the module.
   */
  public SwerveModuleVelocity getState() {
    return new SwerveModuleVelocity(
        driveEncoder.getRate(), new Rotation2d(turningEncoder.getDistance()));
  }

  /**
   * Returns the current position of the module.
   *
   * @return The current position of the module.
   */
  public SwerveModulePosition getPosition() {
    return new SwerveModulePosition(
        driveEncoder.getDistance(), new Rotation2d(turningEncoder.getDistance()));
  }

  /**
   * Sets the desired state for the module.
   *
   * @param desiredVelocity Desired velocity.
   */
  public void setDesiredVelocity(SwerveModuleVelocity desiredVelocity) {
    var encoderRotation = new Rotation2d(turningEncoder.getDistance());

    // Optimize the desired velocity to avoid spinning further than 90 degrees, then scale velocity
    // by cosine of angle error. This scales down movement perpendicular to the desired direction of
    // travel that can occur when modules change directions. This results in smoother driving.
    SwerveModuleVelocity velocity =
        desiredVelocity.optimize(encoderRotation).cosineScale(encoderRotation);

    // Calculate the drive output from the drive PID controller and feedforward.
    final double driveOutput =
        drivePIDController.calculate(driveEncoder.getRate(), velocity.velocity)
            + driveFeedforward.calculate(desiredVelocity.velocity);

    // Advance the turning setpoint one step along a motion profile toward the desired angle. The
    // profile turns whichever way around reaches the desired angle soonest.
    var turningSample =
        Rotation2dTrapezoidProfile.generate(
                turningConstraints,
                turningSetpoint,
                new Rotation2dTrapezoidProfile.State(velocity.angle, 0.0))
            .sampleAt(TimedRobot.DEFAULT_PERIOD);
    turningSetpoint =
        new Rotation2dTrapezoidProfile.State(turningSample.position, turningSample.velocity);

    // Calculate the turning motor output from the turning PID controller and feedforward.
    final double turnOutput =
        turningPIDController.calculate(
                turningEncoder.getDistance(), turningSetpoint.position.getRadians())
            + turnFeedforward.calculate(turningSetpoint.velocity);

    driveMotor.setVoltage(driveOutput);
    turningMotor.setVoltage(turnOutput);
  }
}
