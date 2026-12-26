// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.trajectory;

import static org.wpilib.units.Units.Seconds;

import java.util.Objects;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.units.measure.Time;

/** Represents a single sample in a Rotation2d exponential profile trajectory. */
public class Rotation2dExponentialProfileSample implements TrajectorySample {
  /** The time of the sample relative to the profile start, in seconds. */
  public final double time;

  /** The angular position at this sample. */
  public final Rotation2d position;

  /** The angular velocity at this sample, in radians per second. */
  public final double velocity;

  /** The angular acceleration at this sample, in radians per second squared. */
  public final double acceleration;

  /** The input applied at this sample. */
  public final double input;

  /**
   * Constructs a Rotation2dExponentialProfileSample.
   *
   * @param time The time of the sample relative to the profile start, in seconds.
   * @param position The angular position at this sample.
   * @param velocity The angular velocity at this sample, in radians per second.
   * @param acceleration The angular acceleration at this sample, in radians per second squared.
   * @param input The input applied at this sample.
   */
  public Rotation2dExponentialProfileSample(
      double time, Rotation2d position, double velocity, double acceleration, double input) {
    this.time = time;
    this.position = position;
    this.velocity = velocity;
    this.acceleration = acceleration;
    this.input = input;
  }

  /**
   * Constructs a Rotation2dExponentialProfileSample.
   *
   * @param time The time of the sample relative to the profile start.
   * @param position The angular position at this sample.
   * @param velocity The angular velocity at this sample, in radians per second.
   * @param acceleration The angular acceleration at this sample, in radians per second squared.
   * @param input The input applied at this sample.
   */
  public Rotation2dExponentialProfileSample(
      Time time, Rotation2d position, double velocity, double acceleration, double input) {
    this(time.in(Seconds), position, velocity, acceleration, input);
  }

  @Override
  public double getTime() {
    return time;
  }

  @Override
  public int hashCode() {
    return Objects.hash(time, position, velocity, acceleration, input);
  }

  @Override
  public boolean equals(Object o) {
    if (this == o) {
      return true;
    }
    if (o == null || getClass() != o.getClass()) {
      return false;
    }

    Rotation2dExponentialProfileSample that = (Rotation2dExponentialProfileSample) o;
    return Double.compare(time, that.time) == 0
        && position.equals(that.position)
        && Double.compare(velocity, that.velocity) == 0
        && Double.compare(acceleration, that.acceleration) == 0
        && Double.compare(input, that.input) == 0;
  }
}
