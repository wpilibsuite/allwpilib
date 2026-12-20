// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.trajectory;

import java.util.List;
import java.util.Objects;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.util.UsageReporting;

/**
 * A trajectory that follows an exponential velocity profile between two rotations.
 *
 * <p>Use this for mechanisms that can rotate freely in either direction, like a swerve module's
 * steering, when the mechanism is limited by its input (e.g., voltage) rather than a fixed
 * acceleration. The profile goes whichever way around reaches the goal soonest. That's usually the
 * shorter way, but a mechanism spinning quickly away from its goal may get there sooner by
 * continuing around than by stopping and reversing.
 *
 * <p>For mechanisms with limited travel, like an arm with hard stops, use {@link
 * ExponentialProfile} instead so the profile never tries to pass through the limits.
 *
 * <p>Initialization:
 *
 * <pre><code>
 * ExponentialProfile.Constraints constraints =
 *   ExponentialProfile.Constraints.fromCharacteristics(kMaxV, kV, kA);
 * Rotation2dExponentialProfile.State previousProfiledReference =
 *   new Rotation2dExponentialProfile.State(initialReference, 0.0);
 * </code></pre>
 *
 * <p>Run on update:
 *
 * <pre><code>
 * var sample =
 *   Rotation2dExponentialProfile.generate(
 *       constraints, previousProfiledReference, unprofiledReference)
 *     .sampleAt(timeSincePreviousUpdate);
 * previousProfiledReference =
 *   new Rotation2dExponentialProfile.State(sample.position, sample.velocity);
 * </code></pre>
 *
 * <p>where `unprofiledReference` is free to change between calls. To compute feedback on the
 * circle, use the rotation difference as the error, e.g. {@code feedback.calculate(0.0,
 * sample.position.minus(measurement).getRadians())}, or use a {@link
 * org.wpilib.math.controller.PIDController} with continuous input enabled over [-π, π].
 */
public final class Rotation2dExponentialProfile
    extends Trajectory<Rotation2dExponentialProfileSample> {
  private static int instances;

  private final ExponentialProfile.Constraints m_constraints;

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
   * Constructs a Rotation2dExponentialProfile from its phase transition samples.
   *
   * @param constraints The constraints on the profile.
   * @param samples The samples of the trajectory.
   * @throws IllegalArgumentException if the list of samples is empty.
   */
  private Rotation2dExponentialProfile(
      ExponentialProfile.Constraints constraints,
      List<Rotation2dExponentialProfileSample> samples) {
    super(samples);
    m_constraints = constraints;

    instances++;
    UsageReporting.reportUsage("Rotation2dExponentialProfile", String.valueOf(instances));
  }

  /**
   * Interpolates between two samples along the profile.
   *
   * <p>The profile's samples are its phase transitions, so the input is constant between
   * consecutive samples. The start sample's state is integrated forward using its input, so the
   * result lies exactly on the profile.
   *
   * @param start The starting sample.
   * @param end The ending sample.
   * @param t The interpolation parameter between 0 and 1.
   * @return The interpolated sample.
   */
  @Override
  public Rotation2dExponentialProfileSample interpolate(
      Rotation2dExponentialProfileSample start, Rotation2dExponentialProfileSample end, double t) {
    if (t <= 0.0) {
      return start;
    } else if (t >= 1.0) {
      return end;
    }

    double dt = t * (end.time - start.time);
    double u = start.input;

    // Integrate the displacement along the line, then map it onto the circle
    var initial = new ExponentialProfile.State(0.0, start.velocity);
    double displacement = ExponentialProfile.computeDistanceFromTime(m_constraints, dt, u, initial);
    double velocity = ExponentialProfile.computeVelocityFromTime(m_constraints, dt, u, initial);

    return new Rotation2dExponentialProfileSample(
        start.time + dt,
        start.position.rotateBy(new Rotation2d(displacement)),
        velocity,
        ExponentialProfile.accelerationAt(m_constraints, velocity, u),
        u);
  }

  /**
   * Generates a profile from the current state to the goal state.
   *
   * <p>The trajectory starts at the current state at t = 0 and ends at the goal state once the
   * profile completes. Sampling past the end of the trajectory returns the goal state. Of all the
   * ways around the circle to the goal, the one that completes soonest is chosen.
   *
   * <p>As with {@link ExponentialProfile}, the goal velocity's magnitude must be less than the
   * constraints' max velocity.
   *
   * @param constraints The constraints on the profile, like maximum input, in radians.
   * @param current The current state.
   * @param goal The desired state when the profile is complete.
   * @return The trajectory from the current state to the goal state.
   */
  public static Rotation2dExponentialProfile generate(
      ExponentialProfile.Constraints constraints, State current, State goal) {
    // The ramp distance is the distance covered while changing from v_i to v_t as fast as possible,
    // which is at full input toward v_t.
    double rampDistance = 0.0;
    if (goal.velocity != current.velocity) {
      double u = goal.velocity > current.velocity ? constraints.maxInput : -constraints.maxInput;
      rampDistance =
          ExponentialProfile.computeDistanceFromVelocity(
              constraints, goal.velocity, u, new ExponentialProfile.State(0.0, current.velocity));

      // A goal velocity at or past the max velocity can't be reached, so the ramp distance isn't
      // finite. Fall back to the shortest way around rather than propagating NaN.
      if (!Double.isFinite(rampDistance)) {
        rampDistance = 0.0;
      }
    }

    var start = new ExponentialProfile.State(0.0, current.velocity);
    return new Rotation2dExponentialProfile(
        constraints,
        WrappedProfile.generate(
            current.position,
            goal.position,
            rampDistance,
            displacement ->
                ExponentialProfile.generate(
                    constraints, start, new ExponentialProfile.State(displacement, goal.velocity)),
            sample -> sample.position,
            (sample, position) ->
                new Rotation2dExponentialProfileSample(
                    sample.time, position, sample.velocity, sample.acceleration, sample.input)));
  }
}
