// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.controller;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.linalg.DARE;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.linalg.Vector;
import org.wpilib.math.numbers.N1;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.numbers.N5;
import org.wpilib.math.system.Discretization;
import org.wpilib.math.system.LinearSystem;
import org.wpilib.math.trajectory.DifferentialSample;
import org.wpilib.math.util.MathUtil;
import org.wpilib.math.util.Nat;
import org.wpilib.math.util.StateSpaceUtil;
import org.wpilib.util.UsageReporting;

/**
 * The linear time-varying differential drive controller has a similar form to the LQR, but the
 * model used to compute the controller gain is the nonlinear differential drive model linearized
 * around the drivetrain's current state. We precompute gains for important places in our
 * state-space, then interpolate between them with a lookup table to save computational resources.
 *
 * <p>This controller has a flat hierarchy with pose and wheel velocity references and voltage
 * outputs. This is different from a unicycle controller's nested hierarchy where the top-level
 * controller has a pose reference and chassis velocity command outputs, and the low-level
 * controller has wheel velocity references and voltage outputs. Flat hierarchies are easier to tune
 * in one shot.
 */
public class LTVDifferentialDriveController {
  private static int instances;

  private final double m_trackwidth;

  // Continuous velocity dynamics
  private final Matrix<N2, N2> m_A;
  private final Matrix<N2, N2> m_B;

  // LQR cost matrices
  private final Matrix<N5, N5> m_Q;
  private final Matrix<N2, N2> m_R;

  private final double m_dt;

  private Matrix<N5, N1> m_error = new Matrix<>(Nat.N5(), Nat.N1());
  private Matrix<N5, N1> m_tolerance =
      VecBuilder.fill(0.05, 0.05, 0.05, Double.POSITIVE_INFINITY, Double.POSITIVE_INFINITY);

  /**
   * Constructs a linear time-varying differential drive controller.
   *
   * <p>See <a
   * href="https://docs.wpilib.org/en/stable/docs/software/advanced-controls/state-space/state-space-intro.html#lqr-tuning">https://docs.wpilib.org/en/stable/docs/software/advanced-controls/state-space/state-space-intro.html#lqr-tuning</a>
   * for how to select the tolerances.
   *
   * @param plant The differential drive velocity plant.
   * @param trackwidth The distance between the differential drive's left and right wheels in
   *     meters.
   * @param qelems The maximum desired error tolerance for each state.
   * @param relems The maximum desired control effort for each input.
   * @param dt Discretization timestep in seconds.
   * @throws IllegalArgumentException if a tolerance is zero, or a control effort tolerance is
   *     infinite.
   */
  public LTVDifferentialDriveController(
      LinearSystem<N2, N2, N2> plant,
      double trackwidth,
      Vector<N5> qelems,
      Vector<N2> relems,
      double dt) {
    requireNonNullParam(plant, "plant", "LTVDifferentialDriveController");
    requireNonNullParam(qelems, "qelems", "LTVDifferentialDriveController");
    requireNonNullParam(relems, "relems", "LTVDifferentialDriveController");
    m_trackwidth = trackwidth;
    m_A = plant.getA();
    m_B = plant.getB();
    m_Q = StateSpaceUtil.costMatrix(qelems);
    m_R = StateSpaceUtil.costMatrix(relems);
    m_dt = dt;

    if (m_Q.getStorage().hasUncountable()) {
      throw new IllegalArgumentException("Q must be finite.\n\nQ =\n" + m_Q);
    }
    if (m_R.getStorage().hasUncountable() || m_R.get(0, 0) == 0.0 || m_R.get(1, 1) == 0.0) {
      throw new IllegalArgumentException("R must be finite and positive definite.\n\nR =\n" + m_R);
    }

    instances++;
    UsageReporting.reportUsage("LTVDifferentialDriveController", String.valueOf(instances));
  }

  /**
   * Returns true if the pose error is within tolerance of the reference.
   *
   * @return True if the pose error is within tolerance of the reference.
   */
  public boolean atReference() {
    if (m_error == null || m_tolerance == null) {
      return false;
    }
    return Math.abs(m_error.get(0, 0)) < m_tolerance.get(0, 0)
        && Math.abs(m_error.get(1, 0)) < m_tolerance.get(1, 0)
        && Math.abs(m_error.get(2, 0)) < m_tolerance.get(2, 0)
        && Math.abs(m_error.get(3, 0)) < m_tolerance.get(3, 0)
        && Math.abs(m_error.get(4, 0)) < m_tolerance.get(4, 0);
  }

  /**
   * Sets the pose error which is considered tolerable for use with atReference().
   *
   * <p>The default tolerance is (x = 0.05 m, y = 0.05 m, heading = 0.05 rad, left velocity = ∞,
   * right velocity = ∞).
   *
   * @param poseTolerance Pose error which is tolerable.
   * @param leftVelocityTolerance Left velocity error which is tolerable in meters per second.
   * @param rightVelocityTolerance Right velocity error which is tolerable in meters per second.
   */
  public void setTolerance(
      Pose2d poseTolerance, double leftVelocityTolerance, double rightVelocityTolerance) {
    m_tolerance =
        VecBuilder.fill(
            poseTolerance.getX(),
            poseTolerance.getY(),
            poseTolerance.getRotation().getRadians(),
            leftVelocityTolerance,
            rightVelocityTolerance);
  }

  /**
   * Returns the left and right output voltages of the LTV controller.
   *
   * <p>The reference pose, linear velocity, and angular velocity should come from a drivetrain
   * trajectory.
   *
   * @param currentPose The current pose.
   * @param leftVelocity The current left velocity in meters per second.
   * @param rightVelocity The current right velocity in meters per second.
   * @param poseRef The desired pose.
   * @param leftVelocityRef The desired left velocity in meters per second.
   * @param rightVelocityRef The desired right velocity in meters per second.
   * @return Left and right output voltages of the LTV controller.
   */
  public DifferentialDriveWheelVoltages calculate(
      Pose2d currentPose,
      double leftVelocity,
      double rightVelocity,
      Pose2d poseRef,
      double leftVelocityRef,
      double rightVelocityRef) {
    if (currentPose == null || poseRef == null) {
      return new DifferentialDriveWheelVoltages(0.0, 0.0);
    }

    // See theorem 8.7.4 of
    // https://file.tavsys.net/control/controls-engineering-in-frc.pdf

    double velocity = (leftVelocity + rightVelocity) / 2.0;

    var r =
        VecBuilder.fill(
            poseRef.getX(),
            poseRef.getY(),
            poseRef.getRotation().getRadians(),
            leftVelocityRef,
            rightVelocityRef);
    var x =
        VecBuilder.fill(
            currentPose.getX(),
            currentPose.getY(),
            currentPose.getRotation().getRadians(),
            leftVelocity,
            rightVelocity);

    m_error = r.minus(x);
    m_error.set(2, 0, MathUtil.angleModulus(m_error.get(2, 0)));

    // spotless:off
    final double τ = 20.0;
    var A = MatBuilder.fill(Nat.N5(), Nat.N5(),
        0.0, 0.0, 0.0, 0.5, 0.5,
        0.0, -1 / τ, velocity, 0.0, 0.0,
        0.0, 0.0, 0.0, -1.0 / m_trackwidth, 1.0 / m_trackwidth,
        0.0, 0.0, 0.0, m_A.get(0, 0), m_A.get(0, 1),
        0.0, 0.0, 0.0, m_A.get(1, 0), m_A.get(1, 1));
    var B = MatBuilder.fill(Nat.N5(), Nat.N2(),
        0.0, 0.0,
        0.0, 0.0,
        0.0, 0.0,
        m_B.get(0, 0), m_B.get(0, 1),
        m_B.get(1, 0), m_B.get(1, 1));
    // spotless:on

    var discABPair = Discretization.discretizeAB(A, B, m_dt);
    var discA = discABPair.getFirst();
    var discB = discABPair.getSecond();

    var S = DARE.dareNoPrecond(discA, discB, m_Q, m_R);

    // K = (BᵀSB + R)⁻¹BᵀSA
    var K =
        discB
            .transpose()
            .times(S)
            .times(discB)
            .plus(m_R)
            .solve(discB.transpose().times(S).times(discA));

    // spotless:off
    var inRobotFrame = MatBuilder.fill(Nat.N5(), Nat.N5(),
        Math.cos(x.get(2, 0)), Math.sin(x.get(2, 0)), 0.0, 0.0, 0.0,
        -Math.sin(x.get(2, 0)), Math.cos(x.get(2, 0)), 0.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 0.0, 1.0);
    // spotless:on

    var u = K.times(inRobotFrame).times(m_error);

    return new DifferentialDriveWheelVoltages(u.get(0, 0), u.get(1, 0));
  }

  /**
   * Returns the left and right output voltages of the LTV controller.
   *
   * <p>The reference pose, linear velocity, and angular velocity should come from a drivetrain
   * trajectory.
   *
   * @param currentPose The current pose.
   * @param leftVelocity The left velocity in meters per second.
   * @param rightVelocity The right velocity in meters per second.
   * @param desiredState The desired pose, linear velocity, and angular velocity from a trajectory.
   * @return The left and right output voltages of the LTV controller.
   */
  public DifferentialDriveWheelVoltages calculate(
      Pose2d currentPose,
      double leftVelocity,
      double rightVelocity,
      DifferentialSample desiredState) {
    if (currentPose == null || desiredState == null || desiredState.pose == null) {
      return new DifferentialDriveWheelVoltages(0.0, 0.0);
    }
    return calculate(
        currentPose,
        leftVelocity,
        rightVelocity,
        desiredState.pose,
        desiredState.leftVelocity,
        desiredState.rightVelocity);
  }
}
