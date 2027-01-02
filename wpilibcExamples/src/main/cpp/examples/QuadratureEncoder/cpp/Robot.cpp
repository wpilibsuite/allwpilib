// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <numbers>

#include "wpi/framework/TimedRobot.hpp"
#include "wpi/hardware/rotation/QuadratureEncoder.hpp"
#include "wpi/telemetry/Telemetry.hpp"

/**
 * Sample program displaying the value of a quadrature encoder on a
 * dashboard.
 *
 * Quadrature Encoders are digital sensors which can detect the amount the
 * encoder has rotated since starting as well as the direction in which the
 * encoder shaft is rotating. However, encoders cannot tell you the absolute
 * position of the encoder shaft (i.e., it considers where it starts to be the
 * zero position, no matter where it starts), and so can only tell you how much
 * the encoder has rotated since starting.
 *
 * Depending on the precision of an encoder, it will have fewer or greater ticks
 * per revolution; the number of ticks per revolution will affect the conversion
 * between ticks and distance, as specified by SetDistancePerPulse.
 *
 * One of the most common uses of encoders is in the drivetrain, so that the
 * distance that the robot drives can be precisely controlled during the
 * autonomous mode.
 */
class Robot : public wpi::TimedRobot {
 public:
  Robot() {
    /* Defines how far the mechanism attached to the encoder moves per pulse. In
     * this case, we assume that a 360 count encoder is directly attached to a 3
     * inch diameter (1.5inch radius) wheel, and that we want to measure
     * distance in inches.
     */
    encoder.SetDistancePerPulse(1.0 / 360.0 * 2.0 * std::numbers::pi * 1.5);
  }

  void TeleopPeriodic() override {
    // Retrieve the net displacement of the encoder since the last Reset.
    wpi::telemetry::Log("Quadrature Encoder Distance", encoder.GetDistance());

    // Retrieve the current rate of the encoder.
    wpi::telemetry::Log("Quadrature Encoder Rate", encoder.GetRate());
  }

 private:
  /**
   * The first two parameters select the Systemcore channels for the
   * quadrature encoder's A and B signals. The optional third parameter
   * reverses the counting direction when set to true. The final parameter
   * selects the decoding type (X1, X2, or X4) and defaults to X4.
   */
  wpi::QuadratureEncoder encoder{2, 3, false,
                                 wpi::QuadratureEncoder::EncodingType::X4};
};

#ifndef RUNNING_WPILIB_TESTS
int main() {
  return wpi::StartRobot<Robot>();
}
#endif
