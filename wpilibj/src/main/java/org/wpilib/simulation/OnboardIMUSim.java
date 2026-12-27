// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import org.wpilib.hardware.hal.simulation.IMUDataJNI;
import org.wpilib.hardware.hal.simulation.NotifyCallback;

/** Class to control a simulated onboard IMU. */
public final class OnboardIMUSim {
  private OnboardIMUSim() {
    throw new UnsupportedOperationException("This is a utility class!");
  }

  /**
   * Change the x-angle.
   *
   * @param angleRad the new angle
   */
  public static void setAngleX(double angleRad) {
    IMUDataJNI.setAngleX(angleRad);
  }

  /**
   * Change the y-angle.
   *
   * @param angleRad the new angle
   */
  public static void setAngleY(double angleRad) {
    IMUDataJNI.setAngleY(angleRad);
  }

  /**
   * Change the z-angle.
   *
   * @param angleRad the new angle
   */
  public static void setAngleZ(double angleRad) {
    IMUDataJNI.setAngleZ(angleRad);
  }

  /**
   * Change the x-gyro rate.
   *
   * @param rateRadPerSec the new rate
   */
  public static void setGyroRateX(double rateRadPerSec) {
    IMUDataJNI.setGyroRateX(rateRadPerSec);
  }

  /**
   * Change the y-gyro rate.
   *
   * @param rateRadPerSec the new rate
   */
  public static void setGyroRateY(double rateRadPerSec) {
    IMUDataJNI.setGyroRateY(rateRadPerSec);
  }

  /**
   * Change the z-gyro rate.
   *
   * @param rateRadPerSec the new rate
   */
  public static void setGyroRateZ(double rateRadPerSec) {
    IMUDataJNI.setGyroRateZ(rateRadPerSec);
  }

  /**
   * Change the x-accel rate.
   *
   * @param accelMpss the new acceleration
   */
  public static void setAccelX(double accelMpss) {
    IMUDataJNI.setAccelX(accelMpss);
  }

  /**
   * Change the y-accel rate.
   *
   * @param accelMpss the new acceleration
   */
  public static void setAccelY(double accelMpss) {
    IMUDataJNI.setAccelY(accelMpss);
  }

  /**
   * Change the z-accel rate.
   *
   * @param accelMpss the new acceleration
   */
  public static void setAccelZ(double accelMpss) {
    IMUDataJNI.setAccelZ(accelMpss);
  }

  /**
   * Change the yaw.
   *
   * @param angleRad the new yaw angle
   */
  public static void setYaw(double angleRad) {
    IMUDataJNI.setYaw(angleRad);
  }

  /**
   * Register a callback to be run whenever the yaw trim changes.
   *
   * @param callback the callback
   * @param initialNotify whether to call the callback with the initial state
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public static CallbackStore registerYawTrimCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid = IMUDataJNI.registerYawTrimCallback(callback, initialNotify);
    return new CallbackStore(uid, IMUDataJNI::cancelYawTrimCallback);
  }

  /**
   * Get the yaw trim in radians per revolution.
   *
   * @return the yaw trim in radians per revolution
   */
  public static double getYawTrim() {
    return IMUDataJNI.getYawTrim();
  }

  /**
   * Define the yaw trim in radians per revolution.
   *
   * @param yawTrimRadPerRev the new yaw trim in radians per revolution
   */
  public static void setYawTrim(double yawTrimRadPerRev) {
    IMUDataJNI.setYawTrim(yawTrimRadPerRev);
  }
}
