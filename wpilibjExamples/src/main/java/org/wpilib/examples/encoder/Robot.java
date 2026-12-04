// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.encoder;

import org.wpilib.framework.TimedRobot;
import org.wpilib.hardware.discrete.CounterBase;
import org.wpilib.hardware.rotation.Encoder;
import org.wpilib.telemetry.Telemetry;

/**
 * Sample program displaying the value of a quadrature encoder on a dashboard. Quadrature
 * encoders are digital sensors which can detect the amount the encoder has rotated since starting
 * as well as the direction in which the encoder shaft is rotating. However, encoders cannot tell
 * you the absolute position of the encoder shaft (i.e., it considers where it starts to be the zero
 * position, no matter where it starts), and so can only tell you how much the encoder has rotated
 * since starting. Depending on the precision of an encoder, it will have fewer or greater ticks per
 * revolution; the number of ticks per revolution will affect the conversion between ticks and
 * distance, as specified by {@link Encoder#setDistancePerPulse(double)}. One of the most common uses
 * of encoders is in the drivetrain, so that the distance that the robot drives can be precisely
 * controlled during the autonomous mode.
 */
public class Robot extends TimedRobot {
  /**
   * The Encoder object is constructed with 4 parameters, the last two being optional. The first two
   * parameters (2, 3 in this case) refer to the ports on Systemcore which the encoder uses. Because
   * a quadrature encoder has two signal wires, the signals from two DIO ports on Systemcore are
   * used. The third (optional) parameter is a boolean which defaults to false. If you set this
   * parameter to true, the direction of the encoder will be reversed, in case it makes more sense
   * mechanically. The final (optional) parameter specifies encoding rate ({@link
   * CounterBase.EncodingType#X1}, {@link CounterBase.EncodingType#X2}, or {@link
   * CounterBase.EncodingType#X4}) and defaults to {@link CounterBase.EncodingType#X4}. Faster ({@link
   * CounterBase.EncodingType#X4}) encoding gives greater positional precision but more noise in the
   * rate.
   */
  private final Encoder encoder = new Encoder(2, 3, false, CounterBase.EncodingType.X4);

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
    Telemetry.log("Encoder Distance", encoder.getDistance());
    Telemetry.log("Encoder Rate", encoder.getRate());
  }
}
