// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.trajectory;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Random;
import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Rotation2d;

class Rotation2dTrapezoidProfileTest {
  private static final double DT = 0.01;

  /**
   * Runs the profile as a reference filter, regenerating it from the previous sample every DT
   * seconds, and returns the number of steps until the goal is reached.
   *
   * @param constraints The constraints on the profile.
   * @param state The initial state.
   * @param goal The goal state.
   * @param velocitySign The required sign of the velocity throughout, or 0 for no requirement.
   * @return The number of steps until the goal is reached.
   */
  private static int run(
      TrapezoidProfile.Constraints constraints,
      Rotation2dTrapezoidProfile.State state,
      Rotation2dTrapezoidProfile.State goal,
      double velocitySign) {
    for (int i = 0; i < 10000; ++i) {
      if (state.equals(goal)) {
        return i;
      }

      var sample = Rotation2dTrapezoidProfile.generate(constraints, state, goal).sampleAt(DT);
      var next = new Rotation2dTrapezoidProfile.State(sample.position, sample.velocity);

      // Every step must be feasible under the acceleration limit
      assertTrue(
          Math.abs(next.velocity - state.velocity) <= constraints.maxAcceleration * DT + 1e-10);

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
    var constraints = new TrapezoidProfile.Constraints(1.0, 1.0);
    var current = new Rotation2dTrapezoidProfile.State(Rotation2d.fromDegrees(170.0), 0.0);
    var goal = new Rotation2dTrapezoidProfile.State(Rotation2d.fromDegrees(-170.0), 0.0);

    var profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal);

    // The short way is +20° through 180°, not -340° through 0°
    var linear =
        TrapezoidProfile.generate(
            constraints,
            new TrapezoidProfile.State(0.0, 0.0),
            new TrapezoidProfile.State(Math.toRadians(20.0), 0.0));
    assertEquals(linear.duration(), profile.duration(), 1e-12);

    // The positive direction is taken the whole way
    run(constraints, current, goal, 1.0);
  }

  @Test
  void continuesForwardWhenFaster() {
    // Moving at max velocity toward a goal 170° behind. Stopping and reversing takes about 5.5 s,
    // while continuing forward 190° takes about 3.8 s.
    var constraints = new TrapezoidProfile.Constraints(1.0, 1.0);
    var current = new Rotation2dTrapezoidProfile.State(Rotation2d.ZERO, 1.0);
    var goal = new Rotation2dTrapezoidProfile.State(Rotation2d.fromDegrees(-170.0), 0.0);

    var profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal);

    var start = new TrapezoidProfile.State(0.0, 1.0);
    var forward =
        TrapezoidProfile.generate(
            constraints, start, new TrapezoidProfile.State(Math.toRadians(190.0), 0.0));
    var reverse =
        TrapezoidProfile.generate(
            constraints, start, new TrapezoidProfile.State(Math.toRadians(-170.0), 0.0));
    assertTrue(forward.duration() < reverse.duration());
    assertEquals(forward.duration(), profile.duration(), 1e-12);

    // Regenerating every step keeps choosing the forward branch, so the mechanism never reverses
    // and arrives when the first profile said it would
    int steps = run(constraints, current, goal, 1.0);
    assertEquals(profile.duration(), steps * DT, 2.0 * DT);
  }

  @Test
  void prefersPositiveDirectionOnTie() {
    var constraints = new TrapezoidProfile.Constraints(1.0, 1.0);
    var current = new Rotation2dTrapezoidProfile.State(Rotation2d.ZERO, 0.0);
    var goal = new Rotation2dTrapezoidProfile.State(Rotation2d.PI, 0.0);

    var profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal);
    assertTrue(profile.sampleAt(0.1).velocity > 0.0);
  }

  @Test
  void matchesLinearProfileOnCircle() {
    var constraints = new TrapezoidProfile.Constraints(2.0, 3.0);
    var current = new Rotation2dTrapezoidProfile.State(Rotation2d.fromDegrees(150.0), 0.5);
    var goal = new Rotation2dTrapezoidProfile.State(Rotation2d.fromDegrees(-120.0), -0.25);

    var profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal);
    var linear =
        TrapezoidProfile.generate(
            constraints,
            new TrapezoidProfile.State(0.0, 0.5),
            new TrapezoidProfile.State(Math.toRadians(90.0), -0.25));
    assertEquals(linear.duration(), profile.duration(), 1e-12);

    for (double t = 0.0; t <= profile.duration() + 0.1; t += 0.05) {
      var sample = profile.sampleAt(t);
      var expected = linear.sampleAt(t);
      assertEquals(current.position.rotateBy(new Rotation2d(expected.position)), sample.position);
      assertEquals(expected.velocity, sample.velocity, 1e-12);
      assertEquals(expected.acceleration, sample.acceleration, 1e-12);
    }

    // The end is exactly the goal angle
    assertEquals(goal.position, profile.sampleAt(profile.duration() + 1.0).position);
  }

  @Test
  void choosesFastestBranch() {
    var random = new Random(8611);

    for (int i = 0; i < 10000; ++i) {
      double maxVelocity = 0.1 + 20.0 * random.nextDouble();
      double maxAcceleration = 0.1 + 20.0 * random.nextDouble();
      var constraints = new TrapezoidProfile.Constraints(maxVelocity, maxAcceleration);

      // Include current velocities above the limit and goal velocities that get clamped
      double currentVelocity = maxVelocity * (5.0 * random.nextDouble() - 2.5);
      double goalVelocity = maxVelocity * (3.0 * random.nextDouble() - 1.5);
      double currentAngle = 2.0 * Math.PI * random.nextDouble() - Math.PI;
      double goalAngle = 2.0 * Math.PI * random.nextDouble() - Math.PI;

      var profile =
          Rotation2dTrapezoidProfile.generate(
              constraints,
              new Rotation2dTrapezoidProfile.State(new Rotation2d(currentAngle), currentVelocity),
              new Rotation2dTrapezoidProfile.State(new Rotation2d(goalAngle), goalVelocity));

      // Fast, weakly accelerating mechanisms can travel many turns while changing velocity, so
      // search the turns around the displacement that only changes velocity from v_i to v_t
      // rather than around the current angle. With v_t = 0, that's the stopping distance.
      double clampedGoalVelocity = Math.clamp(goalVelocity, -maxVelocity, maxVelocity);
      double velocityChangeDistance =
          Math.abs(clampedGoalVelocity - currentVelocity)
              * (clampedGoalVelocity + currentVelocity)
              / (2.0 * maxAcceleration);
      long center =
          Math.round((currentAngle + velocityChangeDistance - goalAngle) / (2.0 * Math.PI));

      double best = Double.POSITIVE_INFINITY;
      for (long k = center - 10; k <= center + 10; ++k) {
        var candidate =
            TrapezoidProfile.generate(
                constraints,
                new TrapezoidProfile.State(currentAngle, currentVelocity),
                new TrapezoidProfile.State(goalAngle + 2.0 * Math.PI * k, goalVelocity));
        best = Math.min(best, candidate.duration());
      }

      assertEquals(best, profile.duration(), 1e-9);
    }
  }
}
