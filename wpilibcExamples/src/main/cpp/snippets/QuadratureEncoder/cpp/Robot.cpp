// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/framework/TimedRobot.hpp"
#include "wpi/hardware/rotation/QuadratureEncoder.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/deprecated.hpp"

/**
 * QuadratureEncoder snippets for wpilib-docs.
 * https://docs.wpilib.org/en/stable/docs/software/hardware-apis/sensors/encoders-software.html
 */
WPI_IGNORE_DEPRECATED
class Robot : public wpi::TimedRobot {
 public:
  Robot() {
    // Configures the encoder to return a distance of 4 for every 256 pulses
    // Also changes the units of getRate
    encoder.SetDistancePerPulse(4.0 / 256.0);
    // Reverses the direction of the encoder
    encoder.SetReverseDirection(true);
    // Calculates the rate over the last 100 milliseconds instead of the default
    // 50. A longer window gives a smoother rate, but responds more slowly to
    // changes
    encoder.SetRateWindow(100_ms);
  }

  void TeleopPeriodic() override {
    // Gets the distance traveled
    encoder.GetDistance();

    // Gets the current rate of the encoder
    encoder.GetRate();

    // Gets whether the encoder is stopped
    encoder.GetStopped();

    // Gets the last direction in which the encoder moved
    encoder.GetDirection();

    // Gets the current period of the encoder

    // Resets the encoder to read a distance of zero
    encoder.Reset();
  }

 private:
  // Initializes an encoder on DIO pins 0 and 1
  // Defaults to 4X decoding and non-inverted
  wpi::QuadratureEncoder encoder{0, 1};

  // Initializes an encoder on DIO pins 0 and 1
  // 2X encoding and non-inverted
  wpi::QuadratureEncoder encoder2x{0, 1, false,
                                   wpi::QuadratureEncoder::EncodingType::X2};
};

#ifndef RUNNING_WPILIB_TESTS
int main() {
  return wpi::StartRobot<Robot>();
}
#endif
