// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.romireference.subsystems;

import org.wpilib.command2.SubsystemBase;
import org.wpilib.drive.DifferentialDrive;
import org.wpilib.drivers.motor.Spark;
import org.wpilib.hardware.imu.OnboardIMU;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.telemetry.TelemetryTable;

public class Drivetrain extends SubsystemBase {
  private static final double COUNTS_PER_REVOLUTION = 1440.0;
  private static final double WHEEL_DIAMETER_INCH = 2.75591; // 70 mm

  // The Romi has the left and right motors set to
  // PWM channels 0 and 1 respectively
  private final Spark leftMotor = new Spark(0);
  private final Spark rightMotor = new Spark(1);

  // The Romi has onboard encoders that are hardcoded
  // to use DIO pins 4/5 and 6/7 for the left and right
  private final QuadratureEncoder leftEncoder = new QuadratureEncoder(4, 5);
  private final QuadratureEncoder rightEncoder = new QuadratureEncoder(6, 7);

  // Set up the differential drive controller
  private final DifferentialDrive diffDrive =
      new DifferentialDrive(leftMotor::setThrottle, rightMotor::setThrottle);

  // Set up the onboard IMU
  private final OnboardIMU imu = new OnboardIMU(OnboardIMU.MountOrientation.FLAT);

  /** Creates a new Drivetrain. */
  public Drivetrain() {
    // We need to invert one side of the drivetrain so that positive voltages
    // result in both sides moving forward. Depending on how your robot's
    // gearbox is constructed, you might have to invert the left side instead.
    rightMotor.setInverted(true);

    // Use inches as unit for encoder distances
    leftEncoder.setDistancePerPulse((Math.PI * WHEEL_DIAMETER_INCH) / COUNTS_PER_REVOLUTION);
    rightEncoder.setDistancePerPulse((Math.PI * WHEEL_DIAMETER_INCH) / COUNTS_PER_REVOLUTION);
    resetEncoders();
  }

  public void arcadeDrive(double xaxisVelocity, double zaxisRotate) {
    diffDrive.arcadeDrive(xaxisVelocity, zaxisRotate);
  }

  public void resetEncoders() {
    leftEncoder.reset();
    rightEncoder.reset();
  }

  public int getLeftEncoderCount() {
    return leftEncoder.get();
  }

  public int getRightEncoderCount() {
    return rightEncoder.get();
  }

  public double getLeftDistanceInch() {
    return leftEncoder.getDistance();
  }

  public double getRightDistanceInch() {
    return rightEncoder.getDistance();
  }

  public double getAverageDistanceInch() {
    return (getLeftDistanceInch() + getRightDistanceInch()) / 2.0;
  }

  /**
   * Current angle of the Romi around the X-axis.
   *
   * @return The current angle of the Romi in degrees
   */
  public double getGyroAngleX() {
    return Math.toDegrees(imu.getAngleX());
  }

  /**
   * Current angle of the Romi around the Y-axis.
   *
   * @return The current angle of the Romi in degrees
   */
  public double getGyroAngleY() {
    return Math.toDegrees(imu.getAngleY());
  }

  /**
   * Current angle of the Romi around the Z-axis.
   *
   * @return The current angle of the Romi in degrees
   */
  public double getGyroAngleZ() {
    return Math.toDegrees(imu.getYawRadians());
  }

  /** Reset the gyro yaw. */
  public void resetGyro() {
    imu.resetYaw();
  }

  @Override
  public void periodic() {
    // This method will be called once per scheduler run
  }

  @Override
  public void logTo(TelemetryTable table) {
    super.logTo(table);
    table.log("drive", diffDrive);
    table.log("gyro", imu);
    table.log("gyro angle x", getGyroAngleX());
    table.log("gyro angle y", getGyroAngleY());
    table.log("gyro angle z", getGyroAngleZ());
    table.log("gyro rate x", Math.toDegrees(imu.getGyroRateX()));
    table.log("gyro rate y", Math.toDegrees(imu.getGyroRateY()));
    table.log("gyro rate z", Math.toDegrees(imu.getGyroRateZ()));
    table.log("left distance", getLeftDistanceInch());
    table.log("right distance", getRightDistanceInch());
  }
}
