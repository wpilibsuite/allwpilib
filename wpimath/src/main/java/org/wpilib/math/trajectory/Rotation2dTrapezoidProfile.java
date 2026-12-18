// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.trajectory;

import java.util.ArrayList;
import java.util.List;
import java.util.Objects;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.util.UsageReporting;

/**
 * A trajectory that follows a trapezoid-shaped velocity profile between two rotations.
 *
 * <p>Use this for mechanisms that can rotate freely in either direction, like a swerve module's
 * steering or a drivetrain's heading. The profile goes whichever way around reaches the goal
 * soonest. That's usually the shorter way, but a mechanism spinning quickly away from its goal may
 * get there sooner by continuing around than by stopping and reversing.
 *
 * <p>For mechanisms with limited travel, like an arm with hard stops, use {@link TrapezoidProfile}
 * instead so the profile never tries to pass through the limits.
 *
 * <p>Initialization:
 *
 * <pre><code>
 * TrapezoidProfile.Constraints constraints =
 *   new TrapezoidProfile.Constraints(kMaxAngularVelocity, kMaxAngularAcceleration);
 * Rotation2dTrapezoidProfile.State previousProfiledReference =
 *   new Rotation2dTrapezoidProfile.State(initialReference, 0.0);
 * </code></pre>
 *
 * <p>Run on update:
 *
 * <pre><code>
 * var sample =
 *   Rotation2dTrapezoidProfile.generate(
 *       constraints, previousProfiledReference, unprofiledReference)
 *     .sampleAt(timeSincePreviousUpdate);
 * previousProfiledReference =
 *   new Rotation2dTrapezoidProfile.State(sample.position, sample.velocity);
 * </code></pre>
 *
 * <p>where `unprofiledReference` is free to change between calls. To compute feedback on the
 * circle, use the rotation difference as the error, e.g. {@code feedback.calculate(0.0,
 * sample.position.minus(measurement).getRadians())}, or use a {@link
 * org.wpilib.math.controller.PIDController} with continuous input enabled over [-π, π].
 */
public final class Rotation2dTrapezoidProfile extends Trajectory<Rotation2dTrapezoidProfileSample> {
  private static int instances;

  // The numbered equations in comments below refer to the TrapezoidProfile derivation in
  // wpimath/docs/TrapezoidProfile/TrapezoidProfile.md.

  /** Profile state. */
  public static class State {
    /** The angular position at this state. */
    public Rotation2d position = Rotation2d.ZERO;

    /** The angular velocity at this state, in radians per second. */
    public double velocity;

    /** Default constructor. */
    public State() {}

    /**
     * Constructs a State.
     *
     * @param position The angular position at this state.
     * @param velocity The angular velocity at this state, in radians per second.
     */
    public State(Rotation2d position, double velocity) {
      this.position = position;
      this.velocity = velocity;
    }

    @Override
    public boolean equals(Object other) {
      return other instanceof State rhs
          && this.position.equals(rhs.position)
          && this.velocity == rhs.velocity;
    }

    @Override
    public int hashCode() {
      return Objects.hash(position, velocity);
    }
  }

  /**
   * Constructs a Rotation2dTrapezoidProfile from its phase transition samples.
   *
   * @param samples The samples of the trajectory.
   * @throws IllegalArgumentException if the list of samples is empty.
   */
  private Rotation2dTrapezoidProfile(List<Rotation2dTrapezoidProfileSample> samples) {
    super(samples);

    instances++;
    UsageReporting.reportUsage("Rotation2dTrapezoidProfile", String.valueOf(instances));
  }

  /**
   * Interpolates between two samples along the profile.
   *
   * <p>The profile's samples are its phase transitions, so the acceleration is constant between
   * consecutive samples. The start sample's state is integrated forward using its acceleration, so
   * the result lies exactly on the profile.
   *
   * @param start The starting sample.
   * @param end The ending sample.
   * @param t The interpolation parameter between 0 and 1.
   * @return The interpolated sample.
   */
  @Override
  public Rotation2dTrapezoidProfileSample interpolate(
      Rotation2dTrapezoidProfileSample start, Rotation2dTrapezoidProfileSample end, double t) {
    if (t <= 0.0) {
      return start;
    } else if (t >= 1.0) {
      return end;
    }

    double dt = t * (end.time - start.time);

    // v = v_i + at   (1)
    double velocity = start.velocity + start.acceleration * dt;
    // Δθ = v_i t + at² / 2   (2)
    double displacement = start.velocity * dt + start.acceleration / 2.0 * dt * dt;

    return new Rotation2dTrapezoidProfileSample(
        start.time + dt,
        start.position.rotateBy(new Rotation2d(displacement)),
        velocity,
        start.acceleration);
  }

  /**
   * Generates a profile from the current state to the goal state.
   *
   * <p>The trajectory starts at the current state at t = 0 and ends at the goal state once the
   * profile completes. Sampling past the end of the trajectory returns the goal state. Of all the
   * ways around the circle to the goal, the one that completes soonest is chosen.
   *
   * @param constraints The constraints on the profile, in radians per second and radians per second
   *     squared.
   * @param current The current state.
   * @param goal The desired state when the profile is complete.
   * @return The trajectory from the current state to the goal state.
   */
  public static Rotation2dTrapezoidProfile generate(
      TrapezoidProfile.Constraints constraints, State current, State goal) {
    // TrapezoidProfile moves along a line, but rotations live on a circle (SO(2)). The logarithm of
    // the rotation from the current angle to the goal angle gives a displacement in radians, which
    // a TrapezoidProfile can follow. Each of its samples is then mapped back onto the circle with
    // the exponential, composed with the current angle, so sampled positions are always valid
    // rotations and never need wrapping.
    //
    // Principal logarithm of the rotation from the current angle to the goal angle, in (-π, π]
    double principal = goal.position.minus(current.position).getRadians();

    // Every principal + 2πk reaches the goal, so pick whichever finishes soonest.
    //
    // The threshold displacement d from equation (9) is the distance covered while ramping from v_i
    // to v_t at maximum acceleration. No profile can finish sooner than that ramp, since the
    // velocity has to change by |v_t - v_i| either way. Reaching a goal past d means covering the
    // extra distance on top of the ramp, and reaching a goal short of d means overshooting and
    // coming back, so the farther the goal is from d in either direction, the longer the profile
    // takes. The fastest displacement is therefore one of the two on either side of d.
    //
    // d = |v_t - v_i|(v_t + v_i) / (2 a_m)   (9)
    double goalVelocity =
        Math.clamp(goal.velocity, -constraints.maxVelocity, constraints.maxVelocity);
    double d =
        Math.abs(goalVelocity - current.velocity)
            * (goalVelocity + current.velocity)
            / (2.0 * constraints.maxAcceleration);
    double below = principal + 2.0 * Math.PI * Math.floor((d - principal) / (2.0 * Math.PI));
    double above = below + 2.0 * Math.PI;

    var start = new TrapezoidProfile.State(0.0, current.velocity);
    var belowProfile =
        TrapezoidProfile.generate(
            constraints, start, new TrapezoidProfile.State(below, goal.velocity));
    var aboveProfile =
        TrapezoidProfile.generate(
            constraints, start, new TrapezoidProfile.State(above, goal.velocity));

    // Break ties toward the smaller turn, then toward the positive direction, so the choice is
    // deterministic
    boolean preferAbove = Math.abs(above) <= Math.abs(below);
    TrapezoidProfile profile;
    if (aboveProfile.duration() < belowProfile.duration()) {
      profile = aboveProfile;
    } else if (belowProfile.duration() < aboveProfile.duration()) {
      profile = belowProfile;
    } else {
      profile = preferAbove ? aboveProfile : belowProfile;
    }

    // Map each displacement back onto the circle relative to the current angle
    var linearSamples = profile.getSamples();
    var samples = new ArrayList<Rotation2dTrapezoidProfileSample>(linearSamples.size());
    for (int i = 0; i < linearSamples.size() - 1; ++i) {
      var sample = linearSamples.get(i);
      samples.add(
          new Rotation2dTrapezoidProfileSample(
              sample.time,
              current.position.rotateBy(new Rotation2d(sample.position)),
              sample.velocity,
              sample.acceleration));
    }

    // Use the goal angle directly for the last sample to avoid accumulating floating point error
    var last = linearSamples.getLast();
    samples.add(
        new Rotation2dTrapezoidProfileSample(
            last.time, goal.position, last.velocity, last.acceleration));

    return new Rotation2dTrapezoidProfile(samples);
  }
}
