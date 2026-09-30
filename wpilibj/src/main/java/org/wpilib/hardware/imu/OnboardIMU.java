// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.imu;

import static org.wpilib.units.Units.Radians;

import org.wpilib.hardware.hal.IMUJNI;
import org.wpilib.internal.UnitTelemetry;
import org.wpilib.math.geometry.Quaternion;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.telemetry.TelemetryLoggable;
import org.wpilib.telemetry.TelemetryTable;
import org.wpilib.units.measure.Angle;
import org.wpilib.util.UsageReporting;

/**
 * Onboard IMU for Systemcore, Romi, and XRP.
 *
 * <p>For Romi and XRP, use {@link MountOrientation#FLAT}. Sensor axes follow the firmware's
 * convention, with yaw taken from the continuous Z angle. The simulation extension supplies the
 * sensor data; no separate gyro object is required. Acceleration is in meters per second squared,
 * including gravity.
 */
public class OnboardIMU implements TelemetryLoggable {
  /** A mount orientation of Systemcore. */
  public enum MountOrientation {
    /** Flat (mounted parallel to the ground). */
    FLAT,
    /** Landscape (vertically mounted with long edge of Systemcore parallel to the ground). */
    LANDSCAPE,
    /** Portrait (vertically mounted with the short edge of Systemcore parallel to the ground). */
    PORTRAIT
  }

  /**
   * Constructs a handle to the onboard IMU.
   *
   * @param mountOrientation the mount orientation of Systemcore to determine yaw; use FLAT for Romi
   *     and XRP.
   */
  public OnboardIMU(MountOrientation mountOrientation) {
    m_mountOrientation = mountOrientation;

    UsageReporting.reportUsage("OnboardIMU", "");
  }

  /**
   * Get the yaw value in radians.
   *
   * @return yaw value in radians
   */
  public double getYawRadians() {
    return getYawNoOffset() - m_yawOffset;
  }

  /**
   * Reset the current yaw value to 0. Future reads of the yaw value will be relative to the current
   * orientation.
   */
  public void resetYaw() {
    m_yawOffset = getYawNoOffset();
  }

  /**
   * Set the yaw trim in radians per revolution.
   *
   * @param yawTrimRadPerRev the yaw trim in radians per revolution
   */
  public void setYawTrim(double yawTrimRadPerRev) {
    IMUJNI.setIMUYawTrim(yawTrimRadPerRev);
  }

  /**
   * Set the yaw trim per revolution.
   *
   * @param yawTrim the yaw trim per revolution
   */
  public void setYawTrim(Angle yawTrim) {
    IMUJNI.setIMUYawTrim(yawTrim.in(Radians));
  }

  /**
   * Get the yaw as a Rotation2d.
   *
   * @return yaw
   */
  public Rotation2d getRotation2d() {
    return new Rotation2d(getYawRadians());
  }

  /**
   * Get the 3D orientation as a Rotation3d.
   *
   * @return 3D orientation
   */
  public Rotation3d getRotation3d() {
    return new Rotation3d(getQuaternion());
  }

  /**
   * Get the 3D orientation as a Quaternion.
   *
   * @return 3D orientation
   */
  public Quaternion getQuaternion() {
    double[] quatRaw = new double[4];
    IMUJNI.getIMUQuaternion(quatRaw);
    return new Quaternion(quatRaw[0], quatRaw[1], quatRaw[2], quatRaw[3]);
  }

  /**
   * Get the angle about the X axis of the IMU in radians.
   *
   * @return angle about the X axis in radians
   */
  public double getAngleX() {
    return getRawEulerAngles()[0];
  }

  /**
   * Get the angle about the Y axis of the IMU in radians.
   *
   * @return angle about the Y axis in radians
   */
  public double getAngleY() {
    return getRawEulerAngles()[1];
  }

  /**
   * Get the angle about the Z axis of the IMU in radians.
   *
   * @return angle about the Z axis in radians
   */
  public double getAngleZ() {
    return getRawEulerAngles()[2];
  }

  /**
   * Get the angular rate about the X axis of the IMU in radians per second.
   *
   * @return angular rate about the X axis in radians per second
   */
  public double getGyroRateX() {
    return getRawGyroRates()[0];
  }

  /**
   * Get the angular rate about the Y axis of the IMU in radians per second.
   *
   * @return angular rate about the Y axis in radians per second
   */
  public double getGyroRateY() {
    return getRawGyroRates()[1];
  }

  /**
   * Get the angular rate about the Z axis of the IMU in radians per second.
   *
   * @return angular rate about the Z axis in radians per second
   */
  public double getGyroRateZ() {
    return getRawGyroRates()[2];
  }

  /**
   * Get the acceleration along the X axis of the IMU in meters per second squared.
   *
   * @return acceleration along the X axis in meters per second squared
   */
  public double getAccelX() {
    return getRawAccels()[0];
  }

  /**
   * Get the acceleration along the Y axis of the IMU in meters per second squared.
   *
   * @return acceleration along the Y axis in meters per second squared
   */
  public double getAccelY() {
    return getRawAccels()[1];
  }

  /**
   * Get the acceleration along the Z axis of the IMU in meters per second squared.
   *
   * @return acceleration along the Z axis in meters per second squared
   */
  public double getAccelZ() {
    return getRawAccels()[2];
  }

  @Override
  public void logTo(TelemetryTable table) {
    UnitTelemetry.log(table, "Value", Math.toDegrees(getYawRadians()), "deg");
  }

  @Override
  public String getTelemetryType() {
    return "Gyro";
  }

  private double[] getRawEulerAngles() {
    double[] anglesRaw = new double[3];
    switch (m_mountOrientation) {
      case FLAT -> IMUJNI.getIMUEulerAnglesFlat(anglesRaw);
      case LANDSCAPE -> IMUJNI.getIMUEulerAnglesLandscape(anglesRaw);
      case PORTRAIT -> IMUJNI.getIMUEulerAnglesPortrait(anglesRaw);
      default -> {
        // NOP
      }
    }
    return anglesRaw;
  }

  private double[] getRawGyroRates() {
    double[] ratesRaw = new double[3];
    IMUJNI.getIMUGyroRates(ratesRaw);
    return ratesRaw;
  }

  private double[] getRawAccels() {
    double[] accelsRaw = new double[3];
    IMUJNI.getIMUAcceleration(accelsRaw);
    return accelsRaw;
  }

  private double getYawNoOffset() {
    return switch (m_mountOrientation) {
      case FLAT -> IMUJNI.getIMUYawFlat();
      case LANDSCAPE -> IMUJNI.getIMUYawLandscape();
      case PORTRAIT -> IMUJNI.getIMUYawPortrait();
      default -> 0;
    };
  }

  private final MountOrientation m_mountOrientation;
  private double m_yawOffset;
}
