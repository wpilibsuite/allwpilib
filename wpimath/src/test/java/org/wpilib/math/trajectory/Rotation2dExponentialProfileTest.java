// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.trajectory;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Random;
import org.junit.jupiter.api.Test;
import org.wpilib.math.controller.SimpleMotorFeedforward;
import org.wpilib.math.geometry.Rotation2d;

class Rotation2dExponentialProfileTest {
  private static final double DT = 0.01;
  private static final double kV = 1.0;
  private static final double kA = 0.5;
  private static final SimpleMotorFeedforward feedforward =
      new SimpleMotorFeedforward(0.0, kV, kA, DT);
  private static final ExponentialProfile.Constraints constraints =
      ExponentialProfile.Constraints.fromCharacteristics(12.0, kV, kA);

  /**
   * Runs the profile as a reference filter, regenerating it from the previous sample every DT
   * seconds, and returns the number of steps until the goal is reached.
   *
   * @param state The initial state.
   * @param goal The goal state.
   * @param velocitySign The required sign of the velocity throughout, or 0 for no requirement.
   * @return The number of steps until the goal is reached.
   */
  private static int run(
      Rotation2dExponentialProfile.State state,
      Rotation2dExponentialProfile.State goal,
      double velocitySign) {
    for (int i = 0; i < 10000; ++i) {
      if (state.equals(goal)) {
        return i;
      }

      var sample = Rotation2dExponentialProfile.generate(constraints, state, goal).sampleAt(DT);
      var next = new Rotation2dExponentialProfile.State(sample.position, sample.velocity);

      // Every step must be feasible under the input limit
      assertTrue(
          Math.abs(feedforward.calculate(state.velocity, next.velocity))
              <= constraints.maxInput + 1e-9);

      if (velocitySign != 0.0) {
        assertTrue(
            next.velocity * velocitySign >= -1e-10,
            "Velocity " + next.velocity + " reversed at step " + i);
      }

      state = next;
    }
    throw new AssertionError("Profile never reached the goal");
  }

  @Test
  void crossesWrapPoint() {
    var current = new Rotation2dExponentialProfile.State(Rotation2d.fromDegrees(170.0), 0.0);
    var goal = new Rotation2dExponentialProfile.State(Rotation2d.fromDegrees(-170.0), 0.0);

    var profile = Rotation2dExponentialProfile.generate(constraints, current, goal);

    // The short way is +20° through 180°, not -340° through 0°
    var linear =
        ExponentialProfile.generate(
            constraints,
            new ExponentialProfile.State(0.0, 0.0),
            new ExponentialProfile.State(Math.toRadians(20.0), 0.0));
    assertEquals(linear.duration(), profile.duration(), 1e-12);

    // The positive direction is taken the whole way
    run(current, goal, 1.0);
  }

  @Test
  void continuesForwardWhenFaster() {
    // Moving near max velocity toward a goal 170° behind. Stopping and reversing takes longer than
    // continuing forward 190°.
    var current = new Rotation2dExponentialProfile.State(Rotation2d.ZERO, 11.0);
    var goal = new Rotation2dExponentialProfile.State(Rotation2d.fromDegrees(-170.0), 0.0);

    var profile = Rotation2dExponentialProfile.generate(constraints, current, goal);

    var start = new ExponentialProfile.State(0.0, 11.0);
    var forward =
        ExponentialProfile.generate(
            constraints, start, new ExponentialProfile.State(Math.toRadians(190.0), 0.0));
    var reverse =
        ExponentialProfile.generate(
            constraints, start, new ExponentialProfile.State(Math.toRadians(-170.0), 0.0));
    assertTrue(forward.duration() < reverse.duration());
    assertEquals(forward.duration(), profile.duration(), 1e-12);

    // Regenerating every step keeps choosing the forward branch, so the mechanism never reverses
    // and arrives when the first profile said it would
    int steps = run(current, goal, 1.0);
    assertEquals(profile.duration(), steps * DT, 2.0 * DT);
  }

  @Test
  void prefersPositiveDirectionOnTie() {
    var current = new Rotation2dExponentialProfile.State(Rotation2d.ZERO, 0.0);
    var goal = new Rotation2dExponentialProfile.State(Rotation2d.PI, 0.0);

    var profile = Rotation2dExponentialProfile.generate(constraints, current, goal);
    assertTrue(profile.sampleAt(0.1).velocity > 0.0);
  }

  @Test
  void matchesLinearProfileOnCircle() {
    var current = new Rotation2dExponentialProfile.State(Rotation2d.fromDegrees(150.0), 2.0);
    var goal = new Rotation2dExponentialProfile.State(Rotation2d.fromDegrees(-120.0), -1.0);

    var profile = Rotation2dExponentialProfile.generate(constraints, current, goal);
    var linear =
        ExponentialProfile.generate(
            constraints,
            new ExponentialProfile.State(0.0, 2.0),
            new ExponentialProfile.State(Math.toRadians(90.0), -1.0));
    assertEquals(linear.duration(), profile.duration(), 1e-12);

    for (double t = 0.0; t <= profile.duration() + 0.1; t += 0.01) {
      var sample = profile.sampleAt(t);
      var expected = linear.sampleAt(t);
      assertEquals(
          0.0,
          current
              .position
              .rotateBy(new Rotation2d(expected.position))
              .minus(sample.position)
              .getRadians(),
          1e-12);
      assertEquals(expected.velocity, sample.velocity, 1e-12);
      assertEquals(expected.acceleration, sample.acceleration, 1e-12);
      assertEquals(expected.input, sample.input);
    }

    // The end is exactly the goal angle
    assertEquals(goal.position, profile.sampleAt(profile.duration() + 1.0).position);
  }

  @Test
  void unreachableGoalVelocity() {
    var current = new Rotation2dExponentialProfile.State(Rotation2d.ZERO, 0.0);
    var goal =
        new Rotation2dExponentialProfile.State(
            Rotation2d.fromDegrees(90.0), constraints.maxVelocity());

    // The ramp distance to the max velocity is infinite, so the profile falls back to the shortest
    // way around instead of producing NaN positions
    var profile = Rotation2dExponentialProfile.generate(constraints, current, goal);
    for (var sample : profile.getSamples()) {
      assertTrue(Double.isFinite(sample.position.getRadians()));
    }
    assertEquals(goal.position, profile.getSamples().getLast().position);
  }

  @Test
  void choosesFastestBranch() {
    var random = new Random(8611);

    for (int i = 0; i < 10000; ++i) {
      var profileConstraints =
          ExponentialProfile.Constraints.fromCharacteristics(
              12.0, (0.1 + 2.0 * random.nextDouble()) * kV, (0.02 + random.nextDouble()) * kA);
      double maxVelocity = profileConstraints.maxVelocity();

      // Include current velocities above the max velocity. Goal velocities must be below it to be
      // reachable.
      double currentVelocity = maxVelocity * (2.4 * random.nextDouble() - 1.2);
      double goalVelocity = maxVelocity * (1.98 * random.nextDouble() - 0.99);
      double currentAngle = 2.0 * Math.PI * random.nextDouble() - Math.PI;
      double goalAngle = 2.0 * Math.PI * random.nextDouble() - Math.PI;

      var profile =
          Rotation2dExponentialProfile.generate(
              profileConstraints,
              new Rotation2dExponentialProfile.State(new Rotation2d(currentAngle), currentVelocity),
              new Rotation2dExponentialProfile.State(new Rotation2d(goalAngle), goalVelocity));

      // Fast mechanisms can travel many turns while changing velocity, so search the turns around
      // the displacement that only changes velocity from v_i to v_t at full input rather than
      // around the current angle
      double a = profileConstraints.A;
      double b = profileConstraints.B;
      double u = Math.copySign(profileConstraints.maxInput, goalVelocity - currentVelocity);
      double velocityChangeDistance =
          (goalVelocity - currentVelocity) / a
              - b
                  * u
                  / (a * a)
                  * Math.log((a * goalVelocity + b * u) / (a * currentVelocity + b * u));
      long center =
          Math.round((currentAngle + velocityChangeDistance - goalAngle) / (2.0 * Math.PI));

      double best = Double.POSITIVE_INFINITY;
      for (long k = center - 10; k <= center + 10; ++k) {
        var candidate =
            ExponentialProfile.generate(
                profileConstraints,
                new ExponentialProfile.State(currentAngle, currentVelocity),
                new ExponentialProfile.State(goalAngle + 2.0 * Math.PI * k, goalVelocity));
        best = Math.min(best, candidate.duration());
      }

      assertEquals(best, profile.duration(), 1e-9);
    }
  }
}
