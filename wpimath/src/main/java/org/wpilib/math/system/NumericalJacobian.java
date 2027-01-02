// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.system;

import java.util.function.BiFunction;
import java.util.function.Function;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.numbers.N1;
import org.wpilib.math.util.Nat;
import org.wpilib.math.util.Num;

/** Numerical Jacobian utilities. */
public final class NumericalJacobian {
  private NumericalJacobian() {
    // Utility Class.
  }

  private static final double EPSILON = 1e-5;

  /**
   * Computes the numerical Jacobian with respect to x for f(x).
   *
   * @param <Rows> Number of rows in the Jacobian (rows in the output of f).
   * @param <States> Num representing the number of rows in the output of f.
   * @param <Cols> Number of columns in the Jacobian (rows in x).
   * @param rows Number of rows in the Jacobian (rows in the output of f).
   * @param cols Number of columns in the Jacobian (rows in x).
   * @param f Vector-valued function from which to compute the Jacobian.
   * @param x Vector argument.
   * @return The numerical Jacobian with respect to x for f(x).
   */
  public static <Rows extends Num, Cols extends Num, States extends Num>
      Matrix<Rows, Cols> numericalJacobian(
          Nat<Rows> rows,
          Nat<Cols> cols,
          Function<Matrix<Cols, N1>, Matrix<States, N1>> f,
          Matrix<Cols, N1> x) {
    var result = new Matrix<>(rows, cols);

    for (int i = 0; i < cols.getNum(); i++) {
      var dxPlus = x.copy();
      var dxMinus = x.copy();
      dxPlus.set(i, 0, dxPlus.get(i, 0) + EPSILON);
      dxMinus.set(i, 0, dxMinus.get(i, 0) - EPSILON);
      var dF = f.apply(dxPlus).minus(f.apply(dxMinus)).div(2 * EPSILON);

      result.setColumn(i, Matrix.changeBoundsUnchecked(dF));
    }

    return result;
  }

  /**
   * Returns numerical Jacobian with respect to x for f(x, u, ...).
   *
   * @param <Rows> Number of rows in the Jacobian (rows in the output of f).
   * @param <States> Number of columns in the Jacobian (rows in x).
   * @param <Inputs> Number of rows in u.
   * @param <Outputs> Num representing the number of rows in the output of f.
   * @param rows Number of rows in the Jacobian (rows in the output of f).
   * @param states Number of columns in the Jacobian (rows in x).
   * @param f Vector-valued function from which to compute Jacobian.
   * @param x State vector.
   * @param u Input vector.
   * @return The numerical Jacobian with respect to x for f(x, u, ...).
   */
  public static <Rows extends Num, States extends Num, Inputs extends Num, Outputs extends Num>
      Matrix<Rows, States> numericalJacobianX(
          Nat<Rows> rows,
          Nat<States> states,
          BiFunction<Matrix<States, N1>, Matrix<Inputs, N1>, Matrix<Outputs, N1>> f,
          Matrix<States, N1> x,
          Matrix<Inputs, N1> u) {
    return numericalJacobian(rows, states, _x -> f.apply(_x, u), x);
  }

  /**
   * Returns the numerical Jacobian with respect to u for f(x, u).
   *
   * @param <States> Number of rows in x.
   * @param <Inputs> Number of columns in the Jacobian (rows in u).
   * @param <Rows> Number of rows in the Jacobian (rows in the output of f).
   * @param rows Number of rows in the Jacobian (rows in the output of f).
   * @param inputs Number of columns in the Jacobian (rows in u).
   * @param f Vector-valued function from which to compute the Jacobian.
   * @param x State vector.
   * @param u Input vector.
   * @return the numerical Jacobian with respect to u for f(x, u).
   */
  public static <Rows extends Num, States extends Num, Inputs extends Num>
      Matrix<Rows, Inputs> numericalJacobianU(
          Nat<Rows> rows,
          Nat<Inputs> inputs,
          BiFunction<Matrix<States, N1>, Matrix<Inputs, N1>, Matrix<States, N1>> f,
          Matrix<States, N1> x,
          Matrix<Inputs, N1> u) {
    return numericalJacobian(rows, inputs, _u -> f.apply(x, _u), u);
  }
}
