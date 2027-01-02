// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.sysidroutine.subsystems;

import static org.wpilib.units.Units.Meters;
import static org.wpilib.units.Units.MetersPerSecond;
import static org.wpilib.units.Units.Volts;

import java.util.function.DoubleSupplier;
import org.wpilib.command2.Command;
import org.wpilib.command2.SubsystemBase;
import org.wpilib.command2.sysid.SysIdRoutine;
import org.wpilib.drive.DifferentialDrive;
import org.wpilib.drivers.motor.PWMSparkMax;
import org.wpilib.examples.sysidroutine.Constants.DriveConstants;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.system.RobotController;

public class Drive extends SubsystemBase {
  // The motors on the left side of the drive.
  private final PWMSparkMax leftMotor = new PWMSparkMax(DriveConstants.LEFT_MOTOR1_PORT);

  // The motors on the right side of the drive.
  private final PWMSparkMax rightMotor = new PWMSparkMax(DriveConstants.RIGHT_MOTOR1_PORT);

  // The robot's drive
  private final DifferentialDrive drive =
      new DifferentialDrive(leftMotor::setThrottle, rightMotor::setThrottle);

  // The left-side drive encoder
  private final QuadratureEncoder leftEncoder =
      new QuadratureEncoder(
          DriveConstants.LEFT_ENCODER_PORTS[0],
          DriveConstants.LEFT_ENCODER_PORTS[1],
          DriveConstants.LEFT_ENCODER_REVERSED);

  // The right-side drive encoder
  private final QuadratureEncoder rightEncoder =
      new QuadratureEncoder(
          DriveConstants.RIGHT_ENCODER_PORTS[0],
          DriveConstants.RIGHT_ENCODER_PORTS[1],
          DriveConstants.RIGHT_ENCODER_REVERSED);

  // Create a new SysId routine for characterizing the drive.
  private final SysIdRoutine sysIdRoutine =
      new SysIdRoutine(
          // Use 4 volts for the dynamic test. Change this value to suit your mechanism.
          new SysIdRoutine.Config(null, Volts.of(4), null),
          new SysIdRoutine.Mechanism(
              // Tell SysId how to plumb the driving voltage to the motors.
              voltage -> {
                leftMotor.setVoltage(voltage);
                rightMotor.setVoltage(voltage);
              },
              // Tell SysId how to record a frame of data for each motor on the mechanism being
              // characterized.
              log -> {
                // Record a frame for the left motors.  Since these share an encoder, we consider
                // the entire group to be one motor.
                log.motor("drive-left")
                    .voltage(
                        Volts.of(leftMotor.getThrottle() * RobotController.getBatteryVoltage()))
                    .linearPosition(Meters.of(leftEncoder.getDistance()))
                    .linearVelocity(MetersPerSecond.of(leftEncoder.getRate()));
                // Record a frame for the right motors.  Since these share an encoder, we consider
                // the entire group to be one motor.
                log.motor("drive-right")
                    .voltage(
                        Volts.of(rightMotor.getThrottle() * RobotController.getBatteryVoltage()))
                    .linearPosition(Meters.of(rightEncoder.getDistance()))
                    .linearVelocity(MetersPerSecond.of(rightEncoder.getRate()));
              },
              // Tell SysId to make generated commands require this subsystem, suffix test state in
              // WPILog with this subsystem's name ("drive")
              this));

  /** Creates a new Drive subsystem. */
  public Drive() {
    // Add the second motors on each side of the drivetrain
    leftMotor.addFollower(new PWMSparkMax(DriveConstants.LEFT_MOTOR2_PORT));
    rightMotor.addFollower(new PWMSparkMax(DriveConstants.RIGHT_MOTOR2_PORT));

    // We need to invert one side of the drivetrain so that positive voltages
    // result in both sides moving forward. Depending on how your robot's
    // gearbox is constructed, you might have to invert the left side instead.
    rightMotor.setInverted(true);

    // Sets the distance per pulse for the encoders
    leftEncoder.setDistancePerPulse(DriveConstants.ENCODER_DISTANCE_PER_PULSE);
    rightEncoder.setDistancePerPulse(DriveConstants.ENCODER_DISTANCE_PER_PULSE);
  }

  /**
   * Returns a command that drives the robot with arcade controls.
   *
   * @param fwd the commanded forward movement
   * @param rot the commanded rotation
   */
  public Command arcadeDriveCommand(DoubleSupplier fwd, DoubleSupplier rot) {
    // A split-stick arcade command, with forward/backward controlled by the left
    // hand, and turning controlled by the right.
    return run(() -> drive.arcadeDrive(fwd.getAsDouble(), rot.getAsDouble()))
        .withName("arcadeDrive");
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
