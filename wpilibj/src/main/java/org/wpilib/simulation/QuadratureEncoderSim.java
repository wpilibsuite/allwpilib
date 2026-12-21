// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import java.util.NoSuchElementException;
import org.wpilib.hardware.hal.simulation.NotifyCallback;
import org.wpilib.hardware.hal.simulation.QuadratureEncoderDataJNI;
import org.wpilib.hardware.rotation.QuadratureEncoder;

/** Controls a simulated quadrature encoder. */
public class QuadratureEncoderSim {
  private final int m_index;

  /**
   * Constructs a simulation for a quadrature encoder.
   *
   * @param encoder The quadrature encoder to simulate
   */
  public QuadratureEncoderSim(QuadratureEncoder encoder) {
    m_index = encoder.getFPGAIndex();
  }

  private QuadratureEncoderSim(int index) {
    m_index = index;
  }

  /**
   * Creates a simulation for either digital input channel of a quadrature encoder.
   *
   * @param channel digital input channel
   * @return Simulated object
   * @throws NoSuchElementException if no encoder is configured for that channel
   */
  public static QuadratureEncoderSim createForChannel(int channel) {
    int index = QuadratureEncoderDataJNI.findForChannel(channel);
    if (index < 0) {
      throw new NoSuchElementException("no encoder found for channel " + channel);
    }
    return new QuadratureEncoderSim(index);
  }

  /**
   * Creates a simulation for the quadrature encoder at the given index.
   *
   * @param index simulator index
   * @return Simulated object
   */
  public static QuadratureEncoderSim createForIndex(int index) {
    return new QuadratureEncoderSim(index);
  }

  /**
   * Register a callback on the Initialized property of the encoder.
   *
   * @param callback the callback that will be called whenever the Initialized property is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public CallbackStore registerInitializedCallback(NotifyCallback callback, boolean initialNotify) {
    int uid =
        QuadratureEncoderDataJNI.registerInitializedCallback(m_index, callback, initialNotify);
    return new CallbackStore(m_index, uid, QuadratureEncoderDataJNI::cancelInitializedCallback);
  }

  /**
   * Read the Initialized value of the encoder.
   *
   * @return true if initialized
   */
  public boolean getInitialized() {
    return QuadratureEncoderDataJNI.getInitialized(m_index);
  }

  /**
   * Change the Initialized value of the encoder.
   *
   * @param initialized the new value
   */
  public void setInitialized(boolean initialized) {
    QuadratureEncoderDataJNI.setInitialized(m_index, initialized);
  }

  /**
   * Register a callback on the count property of the encoder.
   *
   * @param callback the callback that will be called whenever the count property is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public CallbackStore registerCountCallback(NotifyCallback callback, boolean initialNotify) {
    int uid = QuadratureEncoderDataJNI.registerCountCallback(m_index, callback, initialNotify);
    return new CallbackStore(m_index, uid, QuadratureEncoderDataJNI::cancelCountCallback);
  }

  /**
   * Read the count of the encoder.
   *
   * @return the count
   */
  public int getCount() {
    return QuadratureEncoderDataJNI.getCount(m_index);
  }

  /**
   * Change the count of the encoder.
   *
   * @param count the new count
   */
  public void setCount(int count) {
    QuadratureEncoderDataJNI.setCount(m_index, count);
  }

  /**
   * Register a callback on the rate of the encoder.
   *
   * @param callback the callback that will be called whenever the rate is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public CallbackStore registerRateCallback(NotifyCallback callback, boolean initialNotify) {
    int uid = QuadratureEncoderDataJNI.registerRateCallback(m_index, callback, initialNotify);
    return new CallbackStore(m_index, uid, QuadratureEncoderDataJNI::cancelRateCallback);
  }

  /**
   * Register a callback to be called whenever the encoder is reset.
   *
   * @param callback the callback
   * @param initialNotify whether to run the callback on the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public CallbackStore registerResetCallback(NotifyCallback callback, boolean initialNotify) {
    int uid = QuadratureEncoderDataJNI.registerResetCallback(m_index, callback, initialNotify);
    return new CallbackStore(m_index, uid, QuadratureEncoderDataJNI::cancelResetCallback);
  }

  /**
   * Check if the encoder has been reset.
   *
   * @return true if reset
   */
  public boolean getReset() {
    return QuadratureEncoderDataJNI.getReset(m_index);
  }

  /**
   * Change the reset property of the encoder.
   *
   * @param reset the new value
   */
  public void setReset(boolean reset) {
    QuadratureEncoderDataJNI.setReset(m_index, reset);
  }

  /**
   * Register a callback on the direction of the encoder.
   *
   * @param callback the callback that will be called whenever the direction is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public CallbackStore registerDirectionCallback(NotifyCallback callback, boolean initialNotify) {
    int uid = QuadratureEncoderDataJNI.registerDirectionCallback(m_index, callback, initialNotify);
    return new CallbackStore(m_index, uid, QuadratureEncoderDataJNI::cancelDirectionCallback);
  }

  /**
   * Get the direction of the encoder.
   *
   * @return the direction of the encoder
   */
  public boolean getDirection() {
    return QuadratureEncoderDataJNI.getDirection(m_index);
  }

  /**
   * Set the direction of the encoder.
   *
   * @param direction the new direction
   */
  public void setDirection(boolean direction) {
    QuadratureEncoderDataJNI.setDirection(m_index, direction);
  }

  /**
   * Register a callback on the reverse direction.
   *
   * @param callback the callback that will be called whenever the reverse direction is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public CallbackStore registerReverseDirectionCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid =
        QuadratureEncoderDataJNI.registerReverseDirectionCallback(m_index, callback, initialNotify);
    return new CallbackStore(
        m_index, uid, QuadratureEncoderDataJNI::cancelReverseDirectionCallback);
  }

  /**
   * Get the reverse direction of the encoder.
   *
   * @return the reverse direction of the encoder
   */
  public boolean getReverseDirection() {
    return QuadratureEncoderDataJNI.getReverseDirection(m_index);
  }

  /**
   * Set the reverse direction.
   *
   * @param reverseDirection the new value
   */
  public void setReverseDirection(boolean reverseDirection) {
    QuadratureEncoderDataJNI.setReverseDirection(m_index, reverseDirection);
  }

  /**
   * Register a callback on the distance per pulse value of this encoder.
   *
   * @param callback the callback that will be called whenever the distance per pulse is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the {@link CallbackStore} object associated with this callback.
   */
  public CallbackStore registerDistancePerPulseCallback(
      NotifyCallback callback, boolean initialNotify) {
    int uid =
        QuadratureEncoderDataJNI.registerDistancePerPulseCallback(m_index, callback, initialNotify);
    return new CallbackStore(
        m_index, uid, QuadratureEncoderDataJNI::cancelDistancePerPulseCallback);
  }

  /**
   * Get the distance per pulse value.
   *
   * @return the distance per pulse value
   */
  public double getDistancePerPulse() {
    return QuadratureEncoderDataJNI.getDistancePerPulse(m_index);
  }

  /**
   * Set the distance per pulse value.
   *
   * @param distancePerPulse the new distancePerPulse
   */
  public void setDistancePerPulse(double distancePerPulse) {
    QuadratureEncoderDataJNI.setDistancePerPulse(m_index, distancePerPulse);
  }

  /**
   * Change the encoder distance.
   *
   * @param distance the new distance
   */
  public void setDistance(double distance) {
    QuadratureEncoderDataJNI.setDistance(m_index, distance);
  }

  /**
   * Read the distance of the encoder.
   *
   * @return the encoder distance
   */
  public double getDistance() {
    return QuadratureEncoderDataJNI.getDistance(m_index);
  }

  /**
   * Change the rate of the encoder.
   *
   * @param rate the new rate
   */
  public void setRate(double rate) {
    QuadratureEncoderDataJNI.setRate(m_index, rate);
  }

  /**
   * Get the rate of the encoder.
   *
   * @return the rate of change
   */
  public double getRate() {
    return QuadratureEncoderDataJNI.getRate(m_index);
  }

  /** Resets all simulation data for this encoder. */
  public void resetData() {
    QuadratureEncoderDataJNI.resetData(m_index);
  }
}
