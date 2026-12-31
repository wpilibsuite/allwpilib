// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.hal.simulation;

import org.wpilib.hardware.hal.ControlWord;
import org.wpilib.hardware.hal.JNIWrapper;

/** JNI for simulator. */
public class SimulatorJNI extends JNIWrapper {
  public static native void setRuntimeType(int type);

  public static native void waitForProgramStart(boolean waitForFirstNotifier);

  public static native void setProgramStarted(boolean started);

  public static native boolean getProgramStarted();

  public static native void setProgramState(long word);

  public static native long nativeGetProgramState();

  public static void getProgramState(ControlWord controlWord) {
    controlWord.update(nativeGetProgramState());
  }

  public static native void restartTiming();

  public static native void pauseTiming();

  public static native void resumeTiming();

  public static native boolean isTimingPaused();

  /**
   * Advances simulated timing by the given amount.
   *
   * @param delta amount to advance in nanoseconds
   */
  public static native void stepTiming(long delta);

  /**
   * Advances simulated timing asynchronously by the given amount.
   *
   * @param delta amount to advance in nanoseconds
   */
  public static native void stepTimingAsync(long delta);

  public static native void resetHandles();

  /**
   * Gets the simulation data index for a CAN module.
   *
   * @param busId CAN bus ID
   * @param module CAN device ID (0-63)
   * @return the index for the module's simulation data
   */
  public static native int getCANModuleIndex(int busId, int module);

  /** Utility class. */
  private SimulatorJNI() {}
}
