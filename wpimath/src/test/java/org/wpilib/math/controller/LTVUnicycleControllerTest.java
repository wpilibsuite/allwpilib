// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.controller;

import static org.junit.jupiter.api.Assertions.assertAll;
import static org.junit.jupiter.api.Assertions.assertDoesNotThrow;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.ArrayList;
import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.geometry.Twist2d;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.trajectory.DrivetrainSplineTrajectoryGenerator;
import org.wpilib.math.trajectory.HolonomicSample;
import org.wpilib.math.trajectory.TrajectoryConfig;
import org.wpilib.math.util.MathUtil;

class LTVUnicycleControllerTest {
  private static final double TOLERANCE = 1 / 12.0;
  private static final double ANGULAR_TOLERANCE = Math.toRadians(2);

  @Test
  void testNullInputs() {
    var controller = new LTVUnicycleController(0.02);

    // A null tolerance makes atReference() return false instead of throwing.
    controller.setTolerance(null);
    assertFalse(controller.atReference());

    // Null poses and null samples produce a zero output instead of throwing.
    assertEquals(0.0, controller.calculate(null, Pose2d.ZERO, 0.0, 0.0).vx);
    assertEquals(0.0, controller.calculate(Pose2d.ZERO, null, 0.0, 0.0).vx);
    assertEquals(0.0, controller.calculate(Pose2d.ZERO, (HolonomicSample) null).vx);

    // Normal operation is unaffected.
    controller.setTolerance(new Pose2d(0.1, 0.1, Rotation2d.fromRadians(0.1)));
    controller.calculate(Pose2d.ZERO, Pose2d.ZERO, 0.0, 0.0);
    assertTrue(controller.atReference());
  }

  @Test
  void testCostMatrixPreconditions() {
    // An infinite state tolerance gives a zero cost, which is allowed
    assertDoesNotThrow(
        () ->
            new LTVUnicycleController(
                VecBuilder.fill(Double.POSITIVE_INFINITY, 0.125, 2.5),
                VecBuilder.fill(4.0, 4.0),
                0.02));

    // 1e-200 is small enough to overflow the cost matrix
    for (double tolerance : new double[] {0.0, Double.NaN, 1e-200}) {
      assertThrows(
          IllegalArgumentException.class,
          () ->
              new LTVUnicycleController(
                  VecBuilder.fill(tolerance, 0.125, 2.5), VecBuilder.fill(4.0, 4.0), 0.02));
    }
    for (double tolerance : new double[] {0.0, Double.NaN, 1e-200, Double.POSITIVE_INFINITY}) {
      assertThrows(
          IllegalArgumentException.class,
          () ->
              new LTVUnicycleController(
                  VecBuilder.fill(0.0625, 0.125, 2.5), VecBuilder.fill(4.0, tolerance), 0.02));
    }
  }

  @Test
  void testReachesReference() {
    final double DT = 0.02;

    final var controller =
        new LTVUnicycleController(
            VecBuilder.fill(0.0625, 0.125, 2.5), VecBuilder.fill(4.0, 4.0), DT);
    var robotPose = new Pose2d(2.7, 23.0, Rotation2d.ZERO);

    final var waypoints = new ArrayList<Pose2d>();
    waypoints.add(new Pose2d(2.75, 22.521, Rotation2d.ZERO));
    waypoints.add(new Pose2d(24.73, 19.68, new Rotation2d(5.846)));
    var config = new TrajectoryConfig(8.8, 0.1);
    final var trajectory = DrivetrainSplineTrajectoryGenerator.generate(waypoints, config);

    final var duration = trajectory.duration();
    for (int i = 0; i < (duration / DT); ++i) {
      var state = trajectory.sampleAt(DT * i);

      var output = controller.calculate(robotPose, state);
      robotPose = robotPose.plus(new Twist2d(output.vx * DT, 0, output.omega * DT).exp());
    }

    final var states = trajectory.getSamples();
    final var endPose = states.getLast().pose;

    // Java lambdas require local variables referenced from a lambda expression
    // must be final or effectively final.
    final var finalRobotPose = robotPose;
    assertAll(
        () -> assertEquals(endPose.getX(), finalRobotPose.getX(), TOLERANCE),
        () -> assertEquals(endPose.getY(), finalRobotPose.getY(), TOLERANCE),
        () ->
            assertEquals(
                0.0,
                MathUtil.angleModulus(
                    endPose.getRotation().getRadians() - finalRobotPose.getRotation().getRadians()),
                ANGULAR_TOLERANCE));
  }

  @Test
  void testNoTurnFromLateralErrorAtStandstill() {
    final double DT = 0.02;

    final var controller =
        new LTVUnicycleController(
            VecBuilder.fill(0.0625, 0.125, 2.5), VecBuilder.fill(4.0, 4.0), DT);

    // Lateral error can't be corrected while stopped, so the controller
    // shouldn't turn in place in response to it
    for (double velocity : new double[] {-1e-6, 0.0, 1e-6}) {
      var output =
          controller.calculate(Pose2d.ZERO, new Pose2d(0.0, 0.1, Rotation2d.ZERO), velocity, 0.0);

      assertEquals(velocity, output.vx, 1e-3);
      assertEquals(0.0, output.vy);
      assertEquals(0.0, output.omega, 1e-3);
    }
  }
}
