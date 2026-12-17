// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.hal.simulation;

import org.wpilib.hardware.hal.JNIWrapper;

/** JNI for Systemcore data. */
public class SystemcoreDataJNI extends JNIWrapper {
  public static native int registerVInVoltageCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelVInVoltageCallback(int uid);

  public static native double getVInVoltage();

  public static native void setVInVoltage(double vInVoltage);

  public static native int registerUserCurrent3V3Callback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelUserCurrent3V3Callback(int uid);

  public static native double getUserCurrent3V3();

  public static native void setUserCurrent3V3(double userCurrent3V3);

  public static native int registerUserActive3V3Callback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelUserActive3V3Callback(int uid);

  public static native boolean getUserActive3V3();

  public static native void setUserActive3V3(boolean userActive3V3);

  public static native int registerUserFaults3V3Callback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelUserFaults3V3Callback(int uid);

  public static native int getUserFaults3V3();

  public static native void setUserFaults3V3(int userFaults3V3);

  public static native int registerBrownoutVoltageCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelBrownoutVoltageCallback(int uid);

  public static native double getBrownoutVoltage();

  public static native void setBrownoutVoltage(double brownoutVoltage);

  public static native int registerBrownoutRecoveryVoltageCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelBrownoutRecoveryVoltageCallback(int uid);

  public static native double getBrownoutRecoveryVoltage();

  public static native void setBrownoutRecoveryVoltage(double brownoutRecoveryVoltage);

  public static native int registerCANBusModeCallback(
      int busId, NotifyCallback callback, boolean initialNotify);

  public static native void cancelCANBusModeCallback(int busId, int uid);

  public static native int getCANBusMode(int busId);

  public static native void setCANBusMode(int busId, int mode);

  public static native int registerCPUTempCallback(NotifyCallback callback, boolean initialNotify);

  public static native void cancelCPUTempCallback(int uid);

  public static native double getCPUTemp();

  public static native void setCPUTemp(double cpuTemp);

  public static native int registerCPUUtilizationCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelCPUUtilizationCallback(int uid);

  public static native double getCPUUtilization();

  public static native void setCPUUtilization(double cpuUtilization);

  public static native int registerRAMAvailableCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelRAMAvailableCallback(int uid);

  public static native long getRAMAvailable();

  public static native void setRAMAvailable(long ramAvailable);

  public static native int registerStorageAvailableCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelStorageAvailableCallback(int uid);

  public static native long getStorageAvailable();

  public static native void setStorageAvailable(long storageAvailable);

  public static native int registerBrownoutCountCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelBrownoutCountCallback(int uid);

  public static native int getBrownoutCount();

  public static native void setBrownoutCount(int brownoutCount);

  public static native int registerTeamNumberCallback(
      NotifyCallback callback, boolean initialNotify);

  public static native void cancelTeamNumberCallback(int uid);

  public static native int getTeamNumber();

  public static native void setTeamNumber(int teamNumber);

  public static native String getSerialNumber();

  public static native void setSerialNumber(String serialNumber);

  public static native void resetData();

  /** Utility class. */
  private SystemcoreDataJNI() {}
}
