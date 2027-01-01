// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.trajectory;

import java.util.ArrayList;
import java.util.List;
import java.util.function.BiFunction;
import java.util.function.DoubleFunction;
import java.util.function.ToDoubleFunction;
import org.wpilib.math.geometry.Rotation2d;

/** Shared logic for profiles between two rotations built from linear profiles. */
final class WrappedProfile {
  private WrappedProfile() {
    throw new UnsupportedOperationException("This is a utility class!");
  }

  /**
   * Generates the samples of a profile between two rotations by following a linear profile along
   * whichever way around the circle reaches the goal soonest.
   *
   * <p>Linear profiles move along a line, but rotations live on a circle (SO(2)). The logarithm of
   * the rotation from the current angle to the goal angle gives a displacement in radians, which a
   * linear profile can follow. Each of its samples is then mapped back onto the circle with the
   * exponential, composed with the current angle, so sampled positions are always valid rotations
   * and never need wrapping.
   *
   * <p>Every principal logarithm + 2πk reaches the goal. No profile can finish sooner than the ramp
   * from the current velocity to the goal velocity, since the velocity has to change either way.
   * Reaching a goal past the ramp distance means covering the extra distance on top of the ramp,
   * and reaching a goal short of it means overshooting and coming back, so the farther the goal is
   * from the ramp distance in either direction, the longer the profile takes. The fastest
   * displacement is therefore one of the two on either side of the ramp distance, and both are
   * generated to pick between them.
   *
   * @param <LinearSample> The linear profile's sample type.
   * @param <Sample> The rotation profile's sample type.
   * @param current The current angle.
   * @param goal The goal angle.
   * @param rampDistance The signed displacement covered while changing from the current velocity to
   *     the goal velocity as fast as the constraints allow, in radians.
   * @param generate Generates the linear profile from zero displacement to the given displacement
   *     in radians.
   * @param position Gets a linear profile sample's position in radians.
   * @param makeSample Makes a rotation profile sample from a linear profile sample and the angle it
   *     maps to on the circle.
   * @return The rotation profile's samples.
   */
  static <LinearSample extends TrajectorySample, Sample> List<Sample> generate(
      Rotation2d current,
      Rotation2d goal,
      double rampDistance,
      DoubleFunction<? extends Trajectory<LinearSample>> generate,
      ToDoubleFunction<LinearSample> position,
      BiFunction<LinearSample, Rotation2d, Sample> makeSample) {
    // Principal logarithm of the rotation from the current angle to the goal angle, in (-π, π]
    double principal = goal.minus(current).getRadians();

    double below =
        principal + 2.0 * Math.PI * Math.floor((rampDistance - principal) / (2.0 * Math.PI));
    double above = below + 2.0 * Math.PI;

    var belowProfile = generate.apply(below);
    var aboveProfile = generate.apply(above);

    // Break ties toward the smaller turn, then toward the positive direction, so the choice is
    // deterministic
    boolean useAbove;
    if (aboveProfile.duration() != belowProfile.duration()) {
      useAbove = aboveProfile.duration() < belowProfile.duration();
    } else {
      useAbove = Math.abs(above) <= Math.abs(below);
    }
    var profile = useAbove ? aboveProfile : belowProfile;

    // Map each displacement back onto the circle relative to the current angle
    var linearSamples = profile.getSamples();
    var samples = new ArrayList<Sample>(linearSamples.size());
    for (int i = 0; i < linearSamples.size() - 1; ++i) {
      var sample = linearSamples.get(i);
      samples.add(
          makeSample.apply(
              sample, current.rotateBy(new Rotation2d(position.applyAsDouble(sample)))));
    }

    // Use the goal angle directly for the last sample to avoid accumulating floating point error
    samples.add(makeSample.apply(linearSamples.getLast(), goal));

    return samples;
  }
}
