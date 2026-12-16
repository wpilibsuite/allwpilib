// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.hal;

/**
 * Quadrature encoder JNI functions.
 *
 * @see "wpi/hal/QuadratureEncoder.h"
 */
public class QuadratureEncoderJNI extends JNIWrapper {
  /**
   * Initializes a quadrature encoder.
   *
   * @param aChannel the A channel
   * @param bChannel the B channel
   * @param reverseDirection true to reverse the counting direction from standard, otherwise false
   * @param encodingType the encoding type
   * @return the created encoder handle
   * @see "HAL_InitializeQuadratureEncoder"
   */
  public static native int initializeQuadratureEncoder(
      int aChannel, int bChannel, boolean reverseDirection, int encodingType);

  /**
   * Frees a quadrature encoder.
   *
   * @param encoderHandle the encoder handle
   * @see "HAL_FreeQuadratureEncoder"
   */
  public static native void freeQuadratureEncoder(int encoderHandle);

  /**
   * Indicates the encoder is used by a simulated device.
   *
   * @param handle the encoder handle
   * @param device simulated device handle
   * @see "HAL_SetQuadratureEncoderSimDevice"
   */
  public static native void setQuadratureEncoderSimDevice(int handle, int device);

  /**
   * Gets the current counts of the encoder after encoding type scaling.
   *
   * <p>This is scaled by the value passed during initialization to encodingType.
   *
   * @param encoderHandle the encoder handle
   * @return the current scaled count
   * @see "HAL_GetQuadratureEncoder"
   */
  public static native int getQuadratureEncoder(int encoderHandle);

  /**
   * Gets the raw counts of the encoder.
   *
   * <p>This is not scaled by any values.
   *
   * @param encoderHandle the encoder handle
   * @return the raw encoder count
   * @see "HAL_GetQuadratureEncoderRaw"
   */
  public static native int getQuadratureEncoderRaw(int encoderHandle);

  /**
   * Gets the scale value used to convert raw encoder counts to scaled counts.
   *
   * <p>Raw counts divided by this value produce the scaled encoder count.
   *
   * @param encoderHandle the encoder handle
   * @return the encoder scale value
   * @see "HAL_GetQuadratureEncoderEncodingScale"
   */
  public static native int getEncodingScaleFactor(int encoderHandle);

  /**
   * Reads the current encoder value.
   *
   * <p>Read the value at this instant. It may still be running, so it reflects the current value.
   * Next time it is read, it might have a different value.
   *
   * @param encoderHandle the encoder handle
   * @see "HAL_ResetQuadratureEncoder"
   */
  public static native void resetQuadratureEncoder(int encoderHandle);

  /**
   * Determines if the clock is stopped.
   *
   * <p>Determines if the encoder's current rate is zero.
   *
   * @param encoderHandle the encoder handle
   * @return true if the encoder's current rate is zero
   * @see "HAL_GetQuadratureEncoderStopped"
   */
  public static native boolean getQuadratureEncoderStopped(int encoderHandle);

  /**
   * Gets the last direction the encoder value changed.
   *
   * @param encoderHandle the encoder handle
   * @return the last direction the encoder value changed
   * @see "HAL_GetQuadratureEncoderDirection"
   */
  public static native boolean getQuadratureEncoderDirection(int encoderHandle);

  /**
   * Gets the current distance traveled by the encoder.
   *
   * <p>This is the encoder count scaled by the distance per pulse set for the encoder.
   *
   * @param encoderHandle the encoder handle
   * @return the encoder distance (units are determined by the units passed to
   *     setQuadratureEncoderDistancePerPulse)
   * @see "HAL_GetQuadratureEncoderDistance"
   */
  public static native double getQuadratureEncoderDistance(int encoderHandle);

  /**
   * Gets the current rate of the encoder.
   *
   * <p>This is the encoder rate scaled by the distance per pulse set for the encoder.
   *
   * @param encoderHandle the encoder handle
   * @return the encoder rate (units are determined by the units passed to
   *     setQuadratureEncoderDistancePerPulse, time value is seconds)
   * @see "HAL_GetQuadratureEncoderRate"
   */
  public static native double getQuadratureEncoderRate(int encoderHandle);

  /**
   * Sets the time window used to calculate the encoder rate.
   *
   * @param encoderHandle the encoder handle
   * @param windowMilliseconds the rate calculation window in milliseconds; valid values are 5
   *     through 255
   * @see "HAL_SetQuadratureEncoderRateWindow"
   */
  public static native void setQuadratureEncoderRateWindow(
      int encoderHandle, int windowMilliseconds);

  /**
   * Sets the distance traveled per encoder pulse. This is used as a scaling factor for the rate and
   * distance calls.
   *
   * @param encoderHandle the encoder handle
   * @param distancePerPulse the distance traveled per encoder pulse (units user defined)
   * @see "HAL_SetQuadratureEncoderDistancePerPulse"
   */
  public static native void setQuadratureEncoderDistancePerPulse(
      int encoderHandle, double distancePerPulse);

  /**
   * Sets if to reverse the direction of the encoder.
   *
   * <p>Note that this is not a toggle. It is an absolute set.
   *
   * @param encoderHandle the encoder handle
   * @param reverseDirection true to reverse the direction, false to not.
   * @see "HAL_SetQuadratureEncoderReverseDirection"
   */
  public static native void setQuadratureEncoderReverseDirection(
      int encoderHandle, boolean reverseDirection);

  /**
   * Gets the FPGA index of the encoder.
   *
   * @param encoderHandle the encoder handle
   * @return the FPGA index of the encoder
   * @see "HAL_GetQuadratureEncoderFPGAIndex"
   */
  public static native int getQuadratureEncoderFPGAIndex(int encoderHandle);

  /**
   * Gets the scale value used to convert raw encoder counts to scaled counts.
   *
   * <p>Raw counts divided by this value produce the scaled encoder count.
   *
   * @param encoderHandle the encoder handle
   * @return the encoder scale value
   * @see "HAL_GetQuadratureEncoderEncodingScale"
   */
  public static native int getQuadratureEncoderEncodingScale(int encoderHandle);

  /**
   * Gets the decoding scale factor of the encoder.
   *
   * <p>This is used to perform the scaling from raw to type scaled values.
   *
   * @param encoderHandle the encoder handle
   * @return the scale value for the encoder
   * @see "HAL_GetQuadratureEncoderDecodingScaleFactor"
   */
  public static native double getQuadratureEncoderDecodingScaleFactor(int encoderHandle);

  /**
   * Gets the user set distance per pulse of the encoder.
   *
   * @param encoderHandle the encoder handle
   * @return the set distance per pulse
   * @see "HAL_GetQuadratureEncoderDistancePerPulse"
   */
  public static native double getQuadratureEncoderDistancePerPulse(int encoderHandle);

  /**
   * Gets the encoding type of the encoder.
   *
   * @param encoderHandle the encoder handle
   * @return the encoding type
   * @see "HAL_GetQuadratureEncoderEncodingType"
   */
  public static native int getQuadratureEncoderEncodingType(int encoderHandle);

  /** Utility class. */
  private QuadratureEncoderJNI() {}
}
