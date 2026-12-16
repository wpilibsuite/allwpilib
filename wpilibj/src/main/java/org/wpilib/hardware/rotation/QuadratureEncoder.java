// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.rotation;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import org.wpilib.hardware.discrete.CounterBase;
import org.wpilib.hardware.hal.QuadratureEncoderJNI;
import org.wpilib.hardware.hal.SimDevice;
import org.wpilib.telemetry.TelemetryLoggable;
import org.wpilib.telemetry.TelemetryTable;
import org.wpilib.util.UsageReporting;

/**
 * Reads shaft rotation and direction from a quadrature encoder.
 *
 * <p>The encoder's A and B signals are out of phase. Their order determines whether the count
 * increases or decreases. Reverse the direction if forward motion produces negative counts.
 *
 * <p>Counting starts immediately. Call {@link #reset()} to zero the count.
 */
public class QuadratureEncoder implements CounterBase, TelemetryLoggable, AutoCloseable {
  int m_encoder; // the HAL encoder object

  /**
   * Allocates the quadrature encoder and starts counting.
   *
   * @param aChannel The a channel.
   * @param bChannel The b channel.
   * @param reverseDirection Whether to reverse the counting direction.
   * @param type The decoding type.
   */
  private void initQuadratureEncoder(
      int aChannel, int bChannel, boolean reverseDirection, final EncodingType type) {
    m_encoder =
        QuadratureEncoderJNI.initializeQuadratureEncoder(
            aChannel, bChannel, reverseDirection, type.value);

    String typeStr =
        switch (type) {
          case X1 -> "QuadratureEncoder:1x";
          case X2 -> "QuadratureEncoder:2x";
          case X4 -> "QuadratureEncoder:4x";
          default -> "QuadratureEncoder";
        };
    UsageReporting.reportUsage("IO[" + aChannel + "," + bChannel + "]", typeStr);
  }

  /**
   * Constructs a quadrature encoder on channels A and B.
   *
   * <p>The encoder will start counting immediately.
   *
   * @param channelA The 'a' SmartIO channel.
   * @param channelB The 'b' SmartIO channel.
   * @param reverseDirection represents the orientation of the encoder and inverts the output values
   *     if necessary so forward represents positive values.
   */
  public QuadratureEncoder(final int channelA, final int channelB, boolean reverseDirection) {
    this(channelA, channelB, reverseDirection, EncodingType.X4);
  }

  /**
   * Constructs a quadrature encoder on channels A and B.
   *
   * <p>The encoder will start counting immediately.
   *
   * @param channelA The 'a' SmartIO channel.
   * @param channelB The 'b' SmartIO channel.
   */
  public QuadratureEncoder(final int channelA, final int channelB) {
    this(channelA, channelB, false);
  }

  /**
   * Constructs a quadrature encoder on channels A and B.
   *
   * <p>The encoder will start counting immediately.
   *
   * @param channelA The 'a' SmartIO channel.
   * @param channelB The 'b' SmartIO channel.
   * @param reverseDirection represents the orientation of the encoder and inverts the output values
   *     if necessary so forward represents positive values.
   * @param encodingType either X1, X2, or X4 to indicate 1X, 2X or 4X decoding. If 4X is selected,
   *     then the returned counts will be 4x the encoder spec'd value since all rising and falling
   *     edges are counted. If 1X or 2X are selected, then the returned value will either exactly
   *     match the spec'd count or be double (2x) the spec'd count.
   */
  public QuadratureEncoder(
      final int channelA,
      final int channelB,
      boolean reverseDirection,
      final EncodingType encodingType) {
    requireNonNullParam(encodingType, "encodingType", "QuadratureEncoder");

    initQuadratureEncoder(channelA, channelB, reverseDirection, encodingType);
  }

  /**
   * Get the Smart I/O index of the encoder.
   *
   * @return The encoder's Smart I/O index.
   */
  public int getFPGAIndex() {
    return QuadratureEncoderJNI.getQuadratureEncoderFPGAIndex(m_encoder);
  }

  /**
   * Used to divide raw encoder counts down to the values returned by get().
   *
   * @return the scale factor used to convert raw encoder counts to scaled count values
   */
  public int getEncodingScale() {
    return QuadratureEncoderJNI.getQuadratureEncoderEncodingScale(m_encoder);
  }

  @Override
  public void close() {
    // if (m_aSource != null && m_allocatedA) {
    //   m_aSource.close();
    //   m_allocatedA = false;
    // }
    // if (m_bSource != null && m_allocatedB) {
    //   m_bSource.close();
    //   m_allocatedB = false;
    // }
    // if (m_indexSource != null && m_allocatedI) {
    //   m_indexSource.close();
    //   m_allocatedI = false;
    // }

    // m_aSource = null;
    // m_bSource = null;
    // m_indexSource = null;
    QuadratureEncoderJNI.freeQuadratureEncoder(m_encoder);
    m_encoder = 0;
  }

  /**
   * Gets the raw value from the encoder. The raw value is the actual count unscaled by the 1x, 2x,
   * or 4x scale factor.
   *
   * @return Current raw count from the encoder
   */
  public int getRaw() {
    return QuadratureEncoderJNI.getQuadratureEncoderRaw(m_encoder);
  }

  /**
   * Gets the current count adjusted for the decoding type.
   *
   * @return The count adjusted for the 1x, 2x, or 4x scale factor.
   */
  @Override
  public int get() {
    return QuadratureEncoderJNI.getQuadratureEncoder(m_encoder);
  }

  /** Resets the encoder count and distance to zero. */
  @Override
  public void reset() {
    QuadratureEncoderJNI.resetQuadratureEncoder(m_encoder);
  }

  /**
   * Determine if the encoder is stopped. The encoder is stopped when its current rate is zero.
   *
   * @return True if the encoder is considered stopped.
   */
  @Override
  public boolean getStopped() {
    return QuadratureEncoderJNI.getQuadratureEncoderStopped(m_encoder);
  }

  /**
   * The last direction the encoder value changed.
   *
   * @return The last direction the encoder value changed.
   */
  @Override
  public boolean getDirection() {
    return QuadratureEncoderJNI.getQuadratureEncoderDirection(m_encoder);
  }

  /**
   * Get the distance the robot has driven since the last reset as scaled by the value from {@link
   * #setDistancePerPulse(double)}.
   *
   * @return The distance driven since the last reset
   */
  public double getDistance() {
    return QuadratureEncoderJNI.getQuadratureEncoderDistance(m_encoder);
  }

  /**
   * Get the current rate of the encoder. Units are distance per second as scaled by the value from
   * setDistancePerPulse().
   *
   * @return The current rate of the encoder.
   */
  public double getRate() {
    return QuadratureEncoderJNI.getQuadratureEncoderRate(m_encoder);
  }

  /**
   * Sets the time window used to calculate the encoder rate.
   *
   * @param windowMilliseconds The rate calculation window in milliseconds. Valid values are 5
   *     through 255. The default is 50.
   */
  public void setRateWindow(int windowMilliseconds) {
    QuadratureEncoderJNI.setQuadratureEncoderRateWindow(m_encoder, windowMilliseconds);
  }

  /**
   * Set the distance per pulse for this encoder. This sets the multiplier used to determine the
   * distance driven based on the count value from the encoder. Do not include the decoding type in
   * this scale. The library already compensates for the decoding type. Set this value based on the
   * encoder's rated Pulses per Revolution and factor in gearing reductions following the encoder
   * shaft. This distance can be in any units you like, linear or angular.
   *
   * @param distancePerPulse The scale factor that will be used to convert pulses to useful units.
   */
  public void setDistancePerPulse(double distancePerPulse) {
    QuadratureEncoderJNI.setQuadratureEncoderDistancePerPulse(m_encoder, distancePerPulse);
  }

  /**
   * Get the distance per pulse for this encoder.
   *
   * @return The scale factor that will be used to convert pulses to useful units.
   */
  public double getDistancePerPulse() {
    return QuadratureEncoderJNI.getQuadratureEncoderDistancePerPulse(m_encoder);
  }

  /**
   * Set the direction sensing for this encoder. This sets the direction sensing on the encoder so
   * that it could count in the correct software direction regardless of the mounting.
   *
   * @param reverseDirection true if the encoder direction should be reversed
   */
  public void setReverseDirection(boolean reverseDirection) {
    QuadratureEncoderJNI.setQuadratureEncoderReverseDirection(m_encoder, reverseDirection);
  }

  /**
   * Indicates this input is used by a simulated device.
   *
   * @param device simulated device handle
   */
  public void setSimDevice(SimDevice device) {
    QuadratureEncoderJNI.setQuadratureEncoderSimDevice(m_encoder, device.getNativeHandle());
  }

  /**
   * Gets the decoding scale factor for scaling raw values to full counts.
   *
   * @return decoding scale factor
   */
  public double getDecodingScaleFactor() {
    return QuadratureEncoderJNI.getQuadratureEncoderDecodingScaleFactor(m_encoder);
  }

  @Override
  public void logTo(TelemetryTable table) {
    table.log("Velocity", getRate());
    table.log("Distance", getDistance());
    table.log("Distance per Tick", getDistancePerPulse());
  }

  @Override
  public String getTelemetryType() {
    return "QuadratureEncoder";
  }
}
