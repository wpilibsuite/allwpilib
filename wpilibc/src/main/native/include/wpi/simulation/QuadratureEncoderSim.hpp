// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>

#include "wpi/simulation/CallbackStore.hpp"

namespace wpi {

class QuadratureEncoder;

namespace sim {

/**
 * Controls a simulated quadrature encoder.
 */
class QuadratureEncoderSim {
 public:
  /**
   * Constructs a simulation for a quadrature encoder.
   *
   * @param encoder The quadrature encoder to simulate
   */
  explicit QuadratureEncoderSim(const QuadratureEncoder& encoder);

  /**
   * Creates a simulation for either digital input channel of a quadrature
   * encoder.
   *
   * @param channel digital input channel
   * @return Simulated object
   * @throws std::out_of_range if no encoder is configured for that channel
   */
  static QuadratureEncoderSim CreateForChannel(int channel);

  /**
   * Creates a simulation for the quadrature encoder at the given index.
   *
   * @param index simulator index
   * @return Simulated object
   */
  static QuadratureEncoderSim CreateForIndex(int index);

  /**
   * Register a callback on the Initialized property of the encoder.
   *
   * @param callback the callback that will be called whenever the Initialized
   *                 property is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  std::unique_ptr<CallbackStore> RegisterInitializedCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Read the Initialized value of the encoder.
   *
   * @return true if initialized
   */
  bool GetInitialized() const;

  /**
   * Change the Initialized value of the encoder.
   *
   * @param initialized the new value
   */
  void SetInitialized(bool initialized);

  /**
   * Register a callback on the count property of the encoder.
   *
   * @param callback the callback that will be called whenever the count
   *                 property is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  std::unique_ptr<CallbackStore> RegisterCountCallback(NotifyCallback callback,
                                                       bool initialNotify);

  /**
   * Read the count of the encoder.
   *
   * @return the count
   */
  int GetCount() const;

  /**
   * Change the count of the encoder.
   *
   * @param count the new count
   */
  void SetCount(int count);

  /**
   * Register a callback on the rate of the encoder.
   *
   * @param callback the callback that will be called whenever the rate is
   *                 changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  std::unique_ptr<CallbackStore> RegisterRateCallback(NotifyCallback callback,
                                                      bool initialNotify);

  /**
   * Register a callback to be called whenever the encoder is reset.
   *
   * @param callback the callback
   * @param initialNotify whether to run the callback on the initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  std::unique_ptr<CallbackStore> RegisterResetCallback(NotifyCallback callback,
                                                       bool initialNotify);

  /**
   * Check if the encoder has been reset.
   *
   * @return true if reset
   */
  bool GetReset() const;

  /**
   * Change the reset property of the encoder.
   *
   * @param reset the new value
   */
  void SetReset(bool reset);

  /**
   * Register a callback on the direction of the encoder.
   *
   * @param callback the callback that will be called whenever the direction
   *                 is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  std::unique_ptr<CallbackStore> RegisterDirectionCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the direction of the encoder.
   *
   * @return the direction of the encoder
   */
  bool GetDirection() const;

  /**
   * Set the direction of the encoder.
   *
   * @param direction the new direction
   */
  void SetDirection(bool direction);

  /**
   * Register a callback on the reverse direction.
   *
   * @param callback the callback that will be called whenever the reverse
   *                 direction is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  std::unique_ptr<CallbackStore> RegisterReverseDirectionCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Get the reverse direction of the encoder.
   *
   * @return the reverse direction of the encoder
   */
  bool GetReverseDirection() const;

  /**
   * Set the reverse direction.
   *
   * @param reverseDirection the new value
   */
  void SetReverseDirection(bool reverseDirection);

  /**
   * Register a callback on the distance per pulse value of this encoder.
   *
   * @param callback the callback that will be called whenever the
   *                 distance per pulse is changed
   * @param initialNotify if true, the callback will be run on the initial value
   * @return the CallbackStore object associated with this callback
   */
  [[nodiscard]]
  std::unique_ptr<CallbackStore> RegisterDistancePerPulseCallback(
      NotifyCallback callback, bool initialNotify);

  /**
   * Read the distance per pulse of the encoder.
   *
   * @return the encoder distance per pulse
   */
  double GetDistancePerPulse() const;

  /**
   * Change the encoder distance per pulse.
   *
   * @param distancePerPulse the new distance per pulse
   */
  void SetDistancePerPulse(double distancePerPulse);

  /**
   * Resets all simulation data for this encoder.
   */
  void ResetData();

  /**
   * Change the encoder distance.
   *
   * @param distance the new distance
   */
  void SetDistance(double distance);

  /**
   * Read the distance of the encoder.
   *
   * @return the encoder distance
   */
  double GetDistance() const;

  /**
   * Change the rate of the encoder.
   *
   * @param rate the new rate
   */
  void SetRate(double rate);

  /**
   * Get the rate of the encoder.
   *
   * @return the rate of change
   */
  double GetRate() const;

 private:
  explicit QuadratureEncoderSim(int index) : m_index{index} {}

  int m_index;
};
}  // namespace sim
}  // namespace wpi
