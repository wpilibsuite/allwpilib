// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/hal/QuadratureEncoder.h"
#include "wpi/hardware/discrete/CounterBase.hpp"
#include "wpi/telemetry/TelemetryLoggable.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/Handle.hpp"

namespace wpi {
/**
 * Reads shaft rotation and direction from a quadrature encoder.
 *
 * The encoder's A and B signals are out of phase. Their order determines
 * whether the count increases or decreases. Reverse the direction if forward
 * motion produces negative counts.
 *
 * Counting starts immediately. Call Reset() to zero the count.
 */
class QuadratureEncoder : public CounterBase,
                          public wpi::telemetry::TelemetryLoggable {
 public:
  /**
   * Constructs a quadrature encoder on channels A and B.
   *
   * The counter will start counting immediately.
   *
   * @param aChannel         The 'a' SmartIO channel.
   * @param bChannel         The 'b' SmartIO channel.
   * @param reverseDirection represents the orientation of the encoder and
   *                         inverts the output values if necessary so forward
   *                         represents positive values.
   * @param encodingType     either X1, X2, or X4 to indicate 1X, 2X or 4X
   *                         decoding. If 4X is selected, the returned counts
   *                         will be 4x the encoder spec'd value since all
   *                         rising and falling edges are counted. If 1X or 2X
   *                         are selected the returned value will either
   *                         exactly match the spec'd count or be double (2x)
   *                         the spec'd count.
   */
  QuadratureEncoder(int aChannel, int bChannel, bool reverseDirection = false,
                    EncodingType encodingType = EncodingType::X4);

  QuadratureEncoder(QuadratureEncoder&&) = default;
  QuadratureEncoder& operator=(QuadratureEncoder&&) = default;

  ~QuadratureEncoder() override = default;

  // CounterBase interface
  /**
   * Gets the current count adjusted for the decoding type.
   *
   * @return The count adjusted for the 1x, 2x, or 4x scale factor.
   */
  int Get() const override;

  /**
   * Resets the encoder count and distance to zero.
   */
  void Reset() override;

  /**
   * Determine if the encoder is stopped.
   *
   * The encoder is stopped when its current rate is zero.
   *
   * @return True if the encoder is considered stopped.
   */
  bool GetStopped() const override;

  /**
   * The last direction the encoder value changed.
   *
   * @return The last direction the encoder value changed.
   */
  bool GetDirection() const override;

  /**
   * Gets the raw value from the encoder.
   *
   * The raw value is the actual count unscaled by the 1x, 2x, or 4x scale
   * factor.
   *
   * @return Current raw count from the encoder
   */
  int GetRaw() const;

  /**
   * The scale factor used to convert raw encoder counts to scaled count values.
   *
   * Used to divide raw encoder counts down to the values returned by Get().
   */
  int GetEncodingScale() const;

  /**
   * Get the distance the robot has driven since the last reset.
   *
   * @return The distance driven since the last reset as scaled by the value
   *         from SetDistancePerPulse().
   */
  double GetDistance() const;

  /**
   * Get the current rate of the encoder.
   *
   * Units are distance per second as scaled by the value from
   * SetDistancePerPulse().
   *
   * @return The current rate of the encoder.
   */
  double GetRate() const;

  /**
   * Sets the time window used to calculate the encoder rate.
   *
   * @param window The rate calculation window. Valid values are 5 ms through
   *               255 ms. The default is 50 ms.
   */
  void SetRateWindow(wpi::units::millisecond_t window);

  /**
   * Set the distance per pulse for this encoder.
   *
   * This sets the multiplier used to determine the distance driven based on the
   * count value from the encoder.
   *
   * Do not include the decoding type in this scale.  The library already
   * compensates for the decoding type.
   *
   * Set this value based on the encoder's rated Pulses per Revolution and
   * factor in gearing reductions following the encoder shaft.
   *
   * This distance can be in any units you like, linear or angular.
   *
   * @param distancePerPulse The scale factor that will be used to convert
   *                         pulses to useful units.
   */
  void SetDistancePerPulse(double distancePerPulse);

  /**
   * Get the distance per pulse for this encoder.
   *
   * @return The scale factor that will be used to convert pulses to useful
   *         units.
   */
  double GetDistancePerPulse() const;

  /**
   * Set the direction sensing for this encoder.
   *
   * This sets the direction sensing on the encoder so that it could count in
   * the correct software direction regardless of the mounting.
   *
   * @param reverseDirection true if the encoder direction should be reversed
   */
  void SetReverseDirection(bool reverseDirection);

  /**
   * Indicates this encoder is used by a simulated device.
   *
   * @param device simulated device handle
   */
  void SetSimDevice(HAL_SimDeviceHandle device);

  /**
   * Gets the Smart I/O index of the encoder.
   *
   * @return The encoder's Smart I/O index.
   */
  int GetFPGAIndex() const;

  void LogTo(wpi::telemetry::TelemetryTable& table) const override;

  std::string_view GetTelemetryType() const override;

 private:
  /**
   * Allocates the quadrature encoder and starts counting.
   *
   * @param aChannel         The a channel.
   * @param bChannel         The b channel.
   * @param reverseDirection If true, counts down instead of up (this is all
   *                         relative)
   * @param encodingType     either X1, X2, or X4 to indicate 1X, 2X or 4X
   *                         decoding. If 4X is selected, the returned counts
   *                         will be 4x the encoder spec'd value since all
   *                         rising and falling edges are counted. If 1X or 2X
   *                         are selected the returned value will either
   *                         exactly match the spec'd count or be double (2x)
   *                         the spec'd count.
   */
  void InitQuadratureEncoder(int aChannel, int bChannel, bool reverseDirection,
                             EncodingType encodingType);

  /**
   * The scale needed to convert a raw counter value into a number of encoder
   * pulses.
   */
  double DecodingScaleFactor() const;

  wpi::util::Handle<HAL_QuadratureEncoderHandle, HAL_FreeQuadratureEncoder>
      m_encoder;
};

}  // namespace wpi
