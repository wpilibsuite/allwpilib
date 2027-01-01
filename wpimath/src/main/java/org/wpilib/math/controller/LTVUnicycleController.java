// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.controller;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.kinematics.ChassisVelocities;
import org.wpilib.math.linalg.DARE;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.linalg.Vector;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.numbers.N3;
import org.wpilib.math.system.Discretization;
import org.wpilib.math.trajectory.HolonomicSample;
import org.wpilib.math.util.Nat;
import org.wpilib.math.util.StateSpaceUtil;
import org.wpilib.util.UsageReporting;

/**
 * The linear time-varying unicycle controller has a similar form to the LQR, but the model used to
 * compute the controller gain is the nonlinear unicycle model linearized around the drivetrain's
 * current state.
 */
public class LTVUnicycleController {
  private static int instances;

  // LQR cost matrices
  private Matrix<N3, N3> m_Q;
  private Matrix<N2, N2> m_R;

  private final double m_dt;

  private Pose2d m_poseError = Pose2d.ZERO;
  private Pose2d m_poseTolerance = new Pose2d(0.05, 0.05, new Rotation2d(0.05));
  private boolean m_enabled = true;

  /**
   * Constructs a linear time-varying unicycle controller with default maximum desired error
   * tolerances of (x = 0.0625 m, y = 0.125 m, heading = 2 rad), default maximum desired control
   * effort of (linear velocity = 1 m/s, angular velocity = 2 rad/s), and default maximum Velocity
   * of 9 m/s.
   *
   * @param dt Discretization timestep in seconds.
   */
  public LTVUnicycleController(double dt) {
    this(VecBuilder.fill(0.0625, 0.125, 2.0), VecBuilder.fill(1.0, 2.0), dt);
  }

  /**
   * Constructs a linear time-varying unicycle controller.
   *
   * <p>See <a
   * href="https://docs.wpilib.org/en/stable/docs/software/advanced-controls/state-space/state-space-intro.html#lqr-tuning">https://docs.wpilib.org/en/stable/docs/software/advanced-controls/state-space/state-space-intro.html#lqr-tuning</a>
   * for how to select the tolerances.
   *
   * <p>The default maximum Velocity is 9 m/s.
   *
   * @param qelems The maximum desired error tolerance for each state (x, y, heading).
   * @param relems The maximum desired control effort for each input (linear velocity, angular
   *     velocity).
   * @param dt Discretization timestep in seconds.
   * @throws IllegalArgumentException if a tolerance is zero, or a control effort tolerance is
   *     infinite.
   */
  public LTVUnicycleController(Vector<N3> qelems, Vector<N2> relems, double dt) {
    requireNonNullParam(qelems, "qelems", "LTVUnicycleController");
    requireNonNullParam(relems, "relems", "LTVUnicycleController");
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
    UsageReporting.reportUsage("LTVUnicycleController", String.valueOf(instances));
  }

  /**
   * Returns true if the pose error is within tolerance of the reference.
   *
   * @return True if the pose error is within tolerance of the reference.
   */
  public boolean atReference() {
    if (m_poseError == null || m_poseTolerance == null) {
      return false;
    }

    final var eTranslate = m_poseError.getTranslation();
    final var eRotate = m_poseError.getRotation();
    final var tolTranslate = m_poseTolerance.getTranslation();
    final var tolRotate = m_poseTolerance.getRotation();
    return Math.abs(eTranslate.getX()) < tolTranslate.getX()
        && Math.abs(eTranslate.getY()) < tolTranslate.getY()
        && Math.abs(eRotate.getRadians()) < tolRotate.getRadians();
  }

  /**
   * Sets the pose error which is considered tolerable for use with atReference().
   *
   * <p>The default tolerance is (x = 0.05 m, y = 0.05 m, heading = 0.05 rad).
   *
   * @param poseTolerance Pose error which is tolerable.
   */
  public void setTolerance(Pose2d poseTolerance) {
    m_poseTolerance = poseTolerance;
  }

  /**
   * Returns the linear and angular velocity outputs of the LTV controller.
   *
   * <p>The reference pose, linear velocity, and angular velocity should come from a drivetrain
   * trajectory.
   *
   * @param currentPose The current pose.
   * @param poseRef The desired pose.
   * @param linearVelocityRef The desired linear velocity in meters per second.
   * @param angularVelocityRef The desired angular velocity in radians per second.
   * @return The linear and angular velocity outputs of the LTV controller.
   */
  public ChassisVelocities calculate(
      Pose2d currentPose, Pose2d poseRef, double linearVelocityRef, double angularVelocityRef) {
    if (currentPose == null || poseRef == null) {
      return new ChassisVelocities(0.0, 0.0, 0.0);
    }

    // See theorem 8.8.1 of
    // https://file.tavsys.net/control/controls-engineering-in-frc.pdf

    if (!m_enabled) {
      return new ChassisVelocities(linearVelocityRef, 0.0, angularVelocityRef);
    }

    m_poseError = poseRef.relativeTo(currentPose);

    // spotless:off
    final double τ = 20.0;
    var A = MatBuilder.fill(Nat.N3(), Nat.N3(),
        0.0, 0.0, 0.0,
        0.0, -1 / τ, linearVelocityRef,
        0.0, 0.0, 0.0);
    var B = MatBuilder.fill(Nat.N3(), Nat.N2(),
        1.0, 0.0,
        0.0, 0.0,
        0.0, 1.0);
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

    var e =
        MatBuilder.fill(
            Nat.N3(),
            Nat.N1(),
            m_poseError.getX(),
            m_poseError.getY(),
            m_poseError.getRotation().getRadians());
    var u = K.times(e);

    return new ChassisVelocities(
        linearVelocityRef + u.get(0, 0), 0.0, angularVelocityRef + u.get(1, 0));
  }

  /**
   * Returns the next output of the LTV controller.
   *
   * <p>The reference pose, linear velocity, and angular velocity should come from a drivetrain
   * trajectory.
   *
   * @param currentPose The current pose.
   * @param desiredState The desired pose, linear velocity, and angular velocity from a trajectory.
   * @return The linear and angular velocity outputs of the LTV controller.
   */
  public ChassisVelocities calculate(Pose2d currentPose, HolonomicSample desiredState) {
    if (currentPose == null
        || desiredState == null
        || desiredState.pose == null
        || desiredState.velocity == null) {
      return new ChassisVelocities(0.0, 0.0, 0.0);
    }

    // The sample velocity is field-relative; the controller needs the
    // robot-relative forward (linear) velocity.
    double linearVelocity =
        desiredState.velocity.toRobotRelative(desiredState.pose.getRotation()).vx;
    return calculate(currentPose, desiredState.pose, linearVelocity, desiredState.velocity.omega);
  }

  /**
   * Enables and disables the controller for troubleshooting purposes.
   *
   * @param enabled If the controller is enabled or not.
   */
  public void setEnabled(boolean enabled) {
    m_enabled = enabled;
  }
}
