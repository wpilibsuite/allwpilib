// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.quadratureencoder;

import org.wpilib.framework.TimedRobot;
import org.wpilib.hardware.discrete.CounterBase;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.telemetry.Telemetry;

/**
 * Sample program displaying the value of a quadrature encoder on a dashboard. Quadrature Encoders
 * are digital sensors which can detect the amount the encoder has rotated since starting as well as
 * the direction in which the encoder shaft is rotating. However, encoders cannot tell you the
 * absolute position of the encoder shaft (i.e., it considers where it starts to be the zero
 * position, no matter where it starts), and so can only tell you how much the encoder has rotated
 * since starting. Depending on the precision of an encoder, it will have fewer or greater ticks per
 * revolution; the number of ticks per revolution will affect the conversion between ticks and
 * distance, as specified by {@link QuadratureEncoder#setDistancePerPulse(double)}. One of the most common uses of encoders is in the
 * drivetrain, so that the distance that the robot drives can be precisely controlled during the
 * autonomous mode.
 */
public class Robot extends TimedRobot {
  /**
   * The first two parameters select the Systemcore channels for the quadrature encoder's A and B
   * signals. The optional third parameter reverses the counting direction when set to true. The
   * final parameter selects the decoding type (X1, X2, or X4) and defaults to X4.
   */
  private final QuadratureEncoder encoder =
      new QuadratureEncoder(2, 3, false, CounterBase.EncodingType.X4);

  /** Called once at the beginning of the robot program. */
  public Robot() {
    /*
     * Defines how far the mechanism attached to the encoder moves per pulse. In
     * this case, we assume that a 360 count encoder is directly
     * attached to a 3 inch diameter (1.5inch radius) wheel,
     * and that we want to measure distance in inches.
     */
    encoder.setDistancePerPulse(1.0 / 360.0 * 2.0 * Math.PI * 1.5);
  }

  @Override
  public void teleopPeriodic() {
    Telemetry.log("Quadrature Encoder Distance", encoder.getDistance());
    Telemetry.log("Quadrature Encoder Rate", encoder.getRate());
  }
}
