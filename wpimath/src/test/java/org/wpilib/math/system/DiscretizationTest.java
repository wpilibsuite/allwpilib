// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.system;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.util.Nat;

class DiscretizationTest {
  // Check that for a simple second-order system that we can easily analyze
  // analytically,
  @Test
  void testDiscretizeA() {
    final var contA = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, 0, 0);
    final var x0 = VecBuilder.fill(1, 1);

    final var discA = Discretization.discretizeA(contA, 1.0);
    final var x1Discrete = discA.times(x0);

    // We now have pos = vel = 1 and accel = 0, which should give us:
    final var x1Truth =
        VecBuilder.fill(
            1.0 * x0.get(0, 0) + 1.0 * x0.get(1, 0), 0.0 * x0.get(0, 0) + 1.0 * x0.get(1, 0));

    assertEquals(x1Truth, x1Discrete);
  }

  // Check that for a simple second-order system that we can easily analyze
  // analytically,
  @Test
  void testDiscretizeAB() {
    final var contA = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, 0, 0);
    final var contB = MatBuilder.fill(Nat.N2(), Nat.N1(), 0, 1);

    final var x0 = VecBuilder.fill(1, 1);
    final var u = VecBuilder.fill(1);

    var discABPair = Discretization.discretizeAB(contA, contB, 1.0);
    var discA = discABPair.getFirst();
    var discB = discABPair.getSecond();

    var x1Discrete = discA.times(x0).plus(discB.times(u));

    // We now have pos = vel = accel = 1, which should give us:
    final var x1Truth =
        VecBuilder.fill(
            1.0 * x0.get(0, 0) + 1.0 * x0.get(1, 0) + 0.5 * u.get(0, 0),
            0.0 * x0.get(0, 0) + 1.0 * x0.get(1, 0) + 1.0 * u.get(0, 0));

    assertEquals(x1Truth, x1Discrete);
  }

  //                                               T
  // Test that the discrete approximation of Q_d ≈ ∫ e^(Aτ) Q e^(Aᵀτ) dτ
  //                                               0
  @Test
  void testDiscretizeSlowModelAQ() {
    final var contA = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, 0, 0);
    final var contQ = MatBuilder.fill(Nat.N2(), Nat.N2(), 1, 0, 0, 1);

    final double dt = 1.0;

    //       T
    // Q_d = ∫ e^(Aτ) Q e^(Aᵀτ) dτ
    //       0
    final var discQIntegrated =
        NumericalIntegration.tsit5(
            (Double t, Matrix<N2, N2> x) ->
                contA.times(t).exp().times(contQ).times(contA.transpose().times(t).exp()),
            0.0,
            new Matrix<>(Nat.N2(), Nat.N2()),
            dt);

    var discAQPair = Discretization.discretizeAQ(contA, contQ, dt);
    var discQ = discAQPair.getSecond();

    assertTrue(
        discQIntegrated.minus(discQ).normF() < 1e-10,
        "Expected these to be nearly equal:\ndiscQ:\n"
            + discQ
            + "\ndiscQIntegrated:\n"
            + discQIntegrated);
  }

  //                                               T
  // Test that the discrete approximation of Q_d ≈ ∫ e^(Aτ) Q e^(Aᵀτ) dτ
  //                                               0
  @Test
  void testDiscretizeFastModelAQ() {
    final var contA = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, 0, -1406.29);
    final var contQ = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.0025, 0, 0, 1);

    final var dt = 0.005;

    //       T
    // Q_d = ∫ e^(Aτ) Q e^(Aᵀτ) dτ
    //       0
    final var discQIntegrated =
        NumericalIntegration.tsit5(
            (Double t, Matrix<N2, N2> x) ->
                contA.times(t).exp().times(contQ).times(contA.transpose().times(t).exp()),
            0.0,
            new Matrix<>(Nat.N2(), Nat.N2()),
            dt);

    var discAQPair = Discretization.discretizeAQ(contA, contQ, dt);
    var discQ = discAQPair.getSecond();

    assertTrue(
        discQIntegrated.minus(discQ).normF() < 1e-5,
        "Expected these to be nearly equal:\ndiscQ:\n"
            + discQ
            + "\ndiscQIntegrated:\n"
            + discQIntegrated);
  }

  // Test that Q_d is accurate when the model's fastest pole is much faster than the timestep.
  // e^(-Aᵀdt) is so large here that computing Q_d directly from one matrix exponential over dt
  // loses all precision.
  @Test
  void testDiscretizeStiffModelAQ() {
    final double a = -3000.0;
    final double q0 = 0.0025;
    final double q1 = 1.0;
    final double dt = 0.02;

    final var contA = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, 0, a);
    final var contQ = MatBuilder.fill(Nat.N2(), Nat.N2(), q0, 0, 0, q1);

    // e^(Aτ) = [1  (e^(aτ) − 1)/a]
    //          [0      e^(aτ)    ]
    //
    // so Q_d = ∫ e^(Aτ) Q e^(Aᵀτ) dτ from 0 to T has a closed-form solution
    final double I1 = Math.expm1(a * dt) / a;
    final double I2 = Math.expm1(2.0 * a * dt) / (2.0 * a);
    final double q01 = q1 * (I2 - I1) / a;
    final var discATruth = MatBuilder.fill(Nat.N2(), Nat.N2(), 1, I1, 0, Math.exp(a * dt));
    final var discQTruth =
        MatBuilder.fill(
            Nat.N2(), Nat.N2(), q0 * dt + q1 * (I2 - 2.0 * I1 + dt) / (a * a), q01, q01, q1 * I2);

    final var discAQPair = Discretization.discretizeAQ(contA, contQ, dt);
    final var discA = discAQPair.getFirst();
    final var discQ = discAQPair.getSecond();

    assertTrue(
        discATruth.minus(discA).normF() < 1e-12,
        "Expected these to be nearly equal:\ndiscA:\n" + discA + "\ndiscATruth:\n" + discATruth);
    assertTrue(
        discQTruth.minus(discQ).normF() < 1e-12 * discQTruth.normF(),
        "Expected these to be nearly equal:\ndiscQ:\n" + discQ + "\ndiscQTruth:\n" + discQTruth);
  }

  // Test that DiscretizeR() works
  @Test
  void testDiscretizeR() {
    var contR = MatBuilder.fill(Nat.N2(), Nat.N2(), 2.0, 0.0, 0.0, 1.0);
    var discRTruth = MatBuilder.fill(Nat.N2(), Nat.N2(), 4.0, 0.0, 0.0, 2.0);

    var discR = Discretization.discretizeR(contR, 0.5);

    assertTrue(
        discRTruth.minus(discR).normF() < 1e-10,
        "Expected these to be nearly equal:\ndiscR:\n" + discR + "\ndiscRTruth:\n" + discRTruth);
  }
}
