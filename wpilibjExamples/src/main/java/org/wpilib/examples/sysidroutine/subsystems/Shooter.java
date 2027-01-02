// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.sysidroutine.subsystems;

import static org.wpilib.units.Units.Rotations;
import static org.wpilib.units.Units.RotationsPerSecond;
import static org.wpilib.units.Units.Volts;

import java.util.function.DoubleSupplier;
import org.wpilib.command2.Command;
import org.wpilib.command2.SubsystemBase;
import org.wpilib.command2.sysid.SysIdRoutine;
import org.wpilib.drivers.motor.PWMSparkMax;
import org.wpilib.examples.sysidroutine.Constants.ShooterConstants;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.math.controller.PIDController;
import org.wpilib.math.controller.SimpleMotorFeedforward;
import org.wpilib.system.RobotController;

public class Shooter extends SubsystemBase {
  // The motor on the shooter wheel .
  private final PWMSparkMax shooterMotor = new PWMSparkMax(ShooterConstants.SHOOTER_MOTOR_PORT);

  // The motor on the feeder wheels.
  private final PWMSparkMax feederMotor = new PWMSparkMax(ShooterConstants.FEEDER_MOTOR_PORT);

  // The shooter wheel encoder
  private final QuadratureEncoder shooterEncoder =
      new QuadratureEncoder(
          ShooterConstants.ENCODER_PORTS[0],
          ShooterConstants.ENCODER_PORTS[1],
          ShooterConstants.ENCODER_REVERSED);

  // Create a new SysId routine for characterizing the shooter.
  private final SysIdRoutine sysIdRoutine =
      new SysIdRoutine(
          // Use 4 volts for the dynamic test. Change this value to suit your mechanism.
          new SysIdRoutine.Config(null, Volts.of(4), null),
          new SysIdRoutine.Mechanism(
              // Tell SysId how to plumb the driving voltage to the motor(s).
              shooterMotor::setVoltage,
              // Tell SysId how to record a frame of data for each motor on the mechanism being
              // characterized.
              log -> {
                // Record a frame for the shooter motor.
                log.motor("shooter-wheel")
                    .voltage(
                        Volts.of(shooterMotor.getThrottle() * RobotController.getBatteryVoltage()))
                    .angularPosition(Rotations.of(shooterEncoder.getDistance()))
                    .angularVelocity(RotationsPerSecond.of(shooterEncoder.getRate()));
              },
              // Tell SysId to make generated commands require this subsystem, suffix test state in
              // WPILog with this subsystem's name ("shooter")
              this));
  // PID controller to run the shooter wheel in closed-loop, set the constants equal to those
  // calculated by SysId
  private final PIDController shooterFeedback = new PIDController(ShooterConstants.kP, 0, 0);
  // Feedforward controller to run the shooter wheel in closed-loop, set the constants equal to
  // those calculated by SysId
  private final SimpleMotorFeedforward shooterFeedforward =
      new SimpleMotorFeedforward(ShooterConstants.kS, ShooterConstants.kV, ShooterConstants.kA);

  /** Creates a new Shooter subsystem. */
  public Shooter() {
    // Sets the distance per pulse for the encoders
    shooterEncoder.setDistancePerPulse(ShooterConstants.ENCODER_DISTANCE_PER_PULSE);
  }

  /**
   * Returns a command that runs the shooter at a specific velocity.
   *
   * @param shooterVelocity The commanded shooter wheel velocity in rotations per second
   */
  public Command runShooter(DoubleSupplier shooterVelocity) {
    // Run shooter wheel at the desired velocity using a PID controller and feedforward.
    return run(() -> {
          shooterMotor.setVoltage(
              shooterFeedback.calculate(shooterEncoder.getRate(), shooterVelocity.getAsDouble())
                  + shooterFeedforward.calculate(shooterVelocity.getAsDouble()));
          feederMotor.setThrottle(ShooterConstants.FEEDER_VELOCITY);
        })
        .finallyDo(
            () -> {
              shooterMotor.setVoltage(0.0);
              feederMotor.setVoltage(0.0);
            })
        .withName("runShooter");
  }

  /**
   * Returns a command that will execute a quasistatic test in the given direction.
   *
   * @param direction The direction (forward or reverse) to run the test in
   */
  public Command sysIdQuasistatic(SysIdRoutine.Direction direction) {
    return sysIdRoutine.quasistatic(direction);
  }

  /**
   * Returns a command that will execute a dynamic test in the given direction.
   *
   * @param direction The direction (forward or reverse) to run the test in
   */
  public Command sysIdDynamic(SysIdRoutine.Direction direction) {
    return sysIdRoutine.dynamic(direction);
  }
}
