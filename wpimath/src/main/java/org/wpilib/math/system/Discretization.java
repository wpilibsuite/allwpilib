// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.system;

import org.ejml.simple.SimpleMatrix;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.util.Num;
import org.wpilib.util.Pair;

/** Discretization helper functions. */
public final class Discretization {
  private Discretization() {
    // Utility class
  }

  /**
   * Discretizes the given continuous A matrix.
   *
   * @param <States> Num representing the number of states.
   * @param contA Continuous system matrix.
   * @param dt Discretization timestep in seconds.
   * @return the discrete matrix system.
   */
  public static <States extends Num> Matrix<States, States> discretizeA(
      Matrix<States, States> contA, double dt) {
    // A_d = eᴬᵀ
    return contA.times(dt).exp();
  }

  /**
   * Discretizes the given continuous A and B matrices.
   *
   * @param <States> Nat representing the states of the system.
   * @param <Inputs> Nat representing the inputs to the system.
   * @param contA Continuous system matrix.
   * @param contB Continuous input matrix.
   * @param dt Discretization timestep in seconds.
   * @return a Pair representing discA and diskB.
   */
  public static <States extends Num, Inputs extends Num>
      Pair<Matrix<States, States>, Matrix<States, Inputs>> discretizeAB(
          Matrix<States, States> contA, Matrix<States, Inputs> contB, double dt) {
    int states = contA.getNumRows();
    int inputs = contB.getNumCols();

    // M = [A  B]
    //     [0  0]
    var M = new Matrix<>(new SimpleMatrix(states + inputs, states + inputs));
    M.assignBlock(0, 0, contA);
    M.assignBlock(0, contA.getNumCols(), contB);

    //  ϕ = eᴹᵀ = [A_d  B_d]
    //            [ 0    I ]
    var phi = M.times(dt).exp();

    var discA = new Matrix<States, States>(new SimpleMatrix(states, states));
    discA.extractFrom(0, 0, phi);

    var discB = new Matrix<States, Inputs>(new SimpleMatrix(states, inputs));
    discB.extractFrom(0, contB.getNumRows(), phi);

    return new Pair<>(discA, discB);
  }

  /**
   * Discretizes the given continuous A and Q matrices.
   *
   * @param <States> Nat representing the number of states.
   * @param contA Continuous system matrix.
   * @param contQ Continuous process noise covariance matrix.
   * @param dt Discretization timestep in seconds.
   * @return a pair representing the discrete system matrix and process noise covariance matrix.
   */
  public static <States extends Num>
      Pair<Matrix<States, States>, Matrix<States, States>> discretizeAQ(
          Matrix<States, States> contA, Matrix<States, States> contQ, double dt) {
    int states = contA.getNumRows();

    // Make continuous Q symmetric if it isn't already
    Matrix<States, States> Q = contQ.plus(contQ.transpose()).div(2.0);

    // ϕ₁₂ below contains A_d⁻¹, which grows exponentially with |A|T. If the system's poles are
    // much faster than the timestep, rounding error in ϕ₁₂ overwhelms Q_d. To avoid that,
    // discretize over h = T/2ⁿ such that |A|h < 1, then double the timestep n times.
    final int n = Math.max(Math.getExponent(contA.normIndP1() * dt) + 1, 0);
    final double h = Math.scalb(dt, -n);

    // M = [−A  Q ]
    //     [ 0  Aᵀ]
    final var M = new Matrix<>(new SimpleMatrix(2 * states, 2 * states));
    M.assignBlock(0, 0, contA.times(-1.0));
    M.assignBlock(0, states, Q);
    M.assignBlock(states, 0, new Matrix<>(new SimpleMatrix(states, states)));
    M.assignBlock(states, states, contA.transpose());

    // ϕ = eᴹʰ = [A_d⁻¹  A_d⁻¹Q_d]
    //           [  0      A_dᵀ  ]
    final var phi = M.times(h).exp();

    // ϕ₁₂ = A_d⁻¹Q_d
    final Matrix<States, States> phi12 = phi.block(states, states, 0, states);

    // ϕ₂₂ = A_dᵀ
    final Matrix<States, States> phi22 = phi.block(states, states, states, states);

    var discA = phi22.transpose();

    Q = discA.times(phi12);

    // Double the timestep n times. Q_d is the covariance after propagating P₀ = 0
    // over one timestep, so propagating over two gives A_d and Q_d for twice the
    // timestep.
    //
    //   xₖ₊₁ = A_d xₖ
    //   Pₖ₊₁ = A_d Pₖ A_dᵀ + Q_d
    //
    //   x₁ = A_d x₀
    //   P₁ = A_d P₀ A_dᵀ + Q_d = Q_d
    //
    //   x₂ = A_d x₁ = A_d²x₀
    //   P₂ = A_d P₁ A_dᵀ + Q_d = A_d Q_d A_dᵀ + Q_d
    //
    // Therefore, doubling the timestep replaces A_d with A_d² and Q_d with
    // A_d Q_d A_dᵀ + Q_d. This only adds positive semidefinite terms, so there's no
    // cancellation.
    for (int i = 0; i < n; ++i) {
      Q = Q.plus(discA.times(Q).times(discA.transpose()));
      discA = discA.times(discA);
    }

    // Make discrete Q symmetric if it isn't already
    final var discQ = Q.plus(Q.transpose()).div(2.0);

    return new Pair<>(discA, discQ);
  }

  /**
   * Returns a discretized version of the provided continuous measurement noise covariance matrix.
   * Note that dt=0.0 divides R by zero.
   *
   * @param <O> Nat representing the number of outputs.
   * @param contR Continuous measurement noise covariance matrix.
   * @param dt Discretization timestep in seconds.
   * @return Discretized version of the provided continuous measurement noise covariance matrix.
   */
  public static <O extends Num> Matrix<O, O> discretizeR(Matrix<O, O> contR, double dt) {
    // R_d = 1/T R
    return contR.div(dt);
  }
}
