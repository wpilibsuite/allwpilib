// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.system;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.ejml.simple.SimpleMatrix;
import org.junit.jupiter.api.Test;
import org.wpilib.UtilityClassTest;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.numbers.N1;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.util.Nat;
import org.wpilib.math.util.Num;

class LinearSystemUtilTest extends UtilityClassTest<LinearSystemUtil> {
  LinearSystemUtilTest() {
    super(LinearSystemUtil.class);
  }

  @Test
  void testIsStabilizable() {
    Matrix<N2, N2> A;
    Matrix<N2, N1> B1 = VecBuilder.fill(0, 1);

    // First eigenvalue is uncontrollable and unstable.
    // Second eigenvalue is controllable and stable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.2, 0, 0, 0.5);
    assertFalse(LinearSystemUtil.isStabilizable(A, B1));

    // First eigenvalue is uncontrollable and marginally stable.
    // Second eigenvalue is controllable and stable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 1, 0, 0, 0.5);
    assertFalse(LinearSystemUtil.isStabilizable(A, B1));

    // First eigenvalue is uncontrollable and stable.
    // Second eigenvalue is controllable and stable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.2, 0, 0, 0.5);
    assertTrue(LinearSystemUtil.isStabilizable(A, B1));

    // First eigenvalue is uncontrollable and stable.
    // Second eigenvalue is controllable and unstable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.2, 0, 0, 1.2);
    assertTrue(LinearSystemUtil.isStabilizable(A, B1));

    // Controllable stable complex eigenvalues (i and -i)
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, -1, 0);
    assertTrue(LinearSystemUtil.isStabilizable(A, B1));

    Matrix<N2, N1> B2 = VecBuilder.fill(0, 0);

    // Uncontrollable stable complex eigenvalues (i and -i)
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, -1, 0);
    assertFalse(LinearSystemUtil.isStabilizable(A, B2));

    // Uncontrollable stable complex eigenvalues (0.5 + √(3)/2i and 0.5 - √(3)/2i)
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, -1, 1, 1);
    assertFalse(LinearSystemUtil.isStabilizable(A, B2));
  }

  @Test
  void testIsDetectable() {
    Matrix<N2, N2> A;
    Matrix<N1, N2> C1 = MatBuilder.fill(Nat.N1(), Nat.N2(), 0, 1);

    // First eigenvalue is unobservable and unstable.
    // Second eigenvalue is observable and stable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.2, 0, 0, 0.5);
    assertFalse(LinearSystemUtil.isDetectable(A, C1));

    // First eigenvalue is unobservable and marginally stable.
    // Second eigenvalue is observable and stable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 1, 0, 0, 0.5);
    assertFalse(LinearSystemUtil.isDetectable(A, C1));

    // First eigenvalue is unobservable and stable.
    // Second eigenvalue is observable and stable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.2, 0, 0, 0.5);
    assertTrue(LinearSystemUtil.isDetectable(A, C1));

    // First eigenvalue is unobservable and stable.
    // Second eigenvalue is observable and unstable.
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.2, 0, 0, 1.2);
    assertTrue(LinearSystemUtil.isDetectable(A, C1));

    // Detectable stable complex eigenvalues (i and -i)
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, -1, 0);
    assertTrue(LinearSystemUtil.isDetectable(A, C1));

    Matrix<N1, N2> C2 = MatBuilder.fill(Nat.N1(), Nat.N2(), 0, 0);

    // Undetectable stable complex eigenvalues (i and -i)
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, 1, -1, 0);
    assertFalse(LinearSystemUtil.isDetectable(A, C2));

    // Undetectable stable complex eigenvalues (0.5 + √(3)/2i and 0.5 - √(3)/2i)
    A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0, -1, 1, 1);
    assertFalse(LinearSystemUtil.isDetectable(A, C2));
  }

  @Test
  void testEigenvalueTolerance() {
    var B = VecBuilder.fill(0.0, 1.0);

    // Uncontrollable eigenvalues within roundoff error of the unit circle are treated as being on
    // it
    for (double sign : new double[] {-1.0, 1.0}) {
      var A1 = MatBuilder.fill(Nat.N2(), Nat.N2(), sign * (1.0 - 1e-10), 0.0, 0.0, 0.5);
      assertFalse(LinearSystemUtil.isStabilizable(A1, B));
      assertFalse(LinearSystemUtil.isDetectable(A1, B.transpose()));

      var A2 = MatBuilder.fill(Nat.N2(), Nat.N2(), sign * (1.0 - 1e-8), 0.0, 0.0, 0.5);
      assertTrue(LinearSystemUtil.isStabilizable(A2, B));
      assertTrue(LinearSystemUtil.isDetectable(A2, B.transpose()));
    }
  }

  @Test
  void testInputScaleInvariance() {
    // Double integrator
    var A = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.0, 0.02, 0.0, 1.0);

    // The inputs' units (e.g., millivolts instead of volts) shouldn't matter
    for (double scale : new double[] {1e-3, 1.0, 1e3}) {
      // Driven through velocity
      var B1 = VecBuilder.fill(0.0, scale);
      assertTrue(LinearSystemUtil.isStabilizable(A, B1), "scale = " + scale);
      assertTrue(LinearSystemUtil.isDetectable(A.transpose(), B1.transpose()), "scale = " + scale);

      // Driven through position
      var B2 = VecBuilder.fill(scale, 0.0);
      assertFalse(LinearSystemUtil.isStabilizable(A, B2), "scale = " + scale);
      assertFalse(LinearSystemUtil.isDetectable(A.transpose(), B2.transpose()), "scale = " + scale);
    }
  }

  @Test
  void testUncontrollableSum() {
    // Each input moves two adjacent states in opposite directions, so the marginally stable sum of
    // the states is uncontrollable. Test several sizes because the rank's roundoff error grows with
    // the number of states.
    for (int states = 2; states <= 8; ++states) {
      var A = SimpleMatrix.identity(states).scale(0.5).plus(0.5 / states);
      var B = new SimpleMatrix(states, states - 1);
      for (int i = 0; i < states - 1; ++i) {
        B.set(i, i, 1.0);
        B.set(i + 1, i, -1.0);
      }

      assertFalse(
          LinearSystemUtil.isStabilizable(new Matrix<Num, Num>(A), new Matrix<Num, Num>(B)),
          "states = " + states);
    }
  }

  @Test
  void testReflectedUnstableMode() {
    // The last mode is unstable or marginally stable and the rest are stable. It can affect the
    // other modes, but they can't affect it, so the system is stabilizable if and only if the input
    // affects it. A reflection spreads the modes across every state, which makes the rank test
    // subject to roundoff error.
    for (int states = 2; states <= 8; ++states) {
      var T = SimpleMatrix.identity(states).minus(2.0 / states);

      for (double eigenvalue : new double[] {-1.1, -1.0, 1.0, 1.1}) {
        for (double coupling : new double[] {0.0, 0.5}) {
          var modes = new SimpleMatrix(states, states);
          for (int row = 0; row < states; ++row) {
            modes.set(row, row, -0.5 + (double) row / (states - 1));
            for (int col = row + 1; col < states; ++col) {
              modes.set(row, col, coupling);
            }
          }
          modes.set(states - 1, states - 1, eigenvalue);
          var A = new Matrix<Num, Num>(T.mult(modes).mult(T.transpose()));

          for (double scale : new double[] {1e-3, 1e-2, 1e-1, 1.0, 1e1, 1e2, 1e3}) {
            var message =
                String.format(
                    "states = %d, eigenvalue = %s, coupling = %s, scale = %s",
                    states, eigenvalue, coupling, scale);

            var input = SimpleMatrix.filled(states, 1, scale);
            var B1 = new Matrix<Num, Num>(T.mult(input));
            assertTrue(LinearSystemUtil.isStabilizable(A, B1), message);
            assertTrue(LinearSystemUtil.isDetectable(A.transpose(), B1.transpose()), message);

            input.set(states - 1, 0, 0.0);
            var B2 = new Matrix<Num, Num>(T.mult(input));
            assertFalse(LinearSystemUtil.isStabilizable(A, B2), message);
            assertFalse(LinearSystemUtil.isDetectable(A.transpose(), B2.transpose()), message);
          }
        }
      }
    }
  }
}
