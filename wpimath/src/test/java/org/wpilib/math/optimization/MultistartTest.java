// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.optimization;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.wpilib.math.autodiff.Variable.cos;
import static org.wpilib.math.autodiff.Variable.exp;
import static org.wpilib.math.autodiff.Variable.pow;
import static org.wpilib.math.autodiff.Variable.sin;
import static org.wpilib.math.optimization.Constraints.lt;
import static org.wpilib.math.optimization.Multistart.multistart;

import java.util.List;
import org.junit.jupiter.api.Test;
import org.wpilib.math.autodiff.Variable;
import org.wpilib.math.optimization.solver.ExitStatus;

class MultistartTest {
  private record DecisionVariables(double x, double y) {}

  private static MultistartResult<DecisionVariables> mishrasBirdFunctionSolve(
      DecisionVariables input) {
    try (var problem = new Problem()) {
      var x = problem.decisionVariable();
      var y = problem.decisionVariable();
      x.setValue(input.x());
      y.setValue(input.y());

      // https://en.wikipedia.org/wiki/Test_functions_for_optimization#Test_functions_for_constrained_optimization
      var J =
          sin(y)
              .times(exp(pow(new Variable(1).minus(cos(x)), 2)))
              .plus(cos(x).times(exp(pow(new Variable(1).minus(sin(y)), 2))))
              .plus(pow(x.minus(y), 2));
      problem.minimize(J);

      problem.subjectTo(lt(pow(x.plus(5), 2).plus(pow(y.plus(5), 2)), 25));

      return new MultistartResult<>(
          problem.solve(), J.value(), new DecisionVariables(x.value(), y.value()));
    }
  }

  @Test
  void testMishrasBirdFunction() {
    assertEquals(0, Variable.totalNativeMemoryUsage());

    var result =
        multistart(
            MultistartTest::mishrasBirdFunctionSolve,
            List.of(new DecisionVariables(-3, -8), new DecisionVariables(-3, -1.5)));

    assertEquals(ExitStatus.SUCCESS, result.status());

    assertEquals(-3.1302468034546564, result.variables().x(), 1e-8);
    assertEquals(-1.5821421769300335, result.variables().y(), 1e-8);

    assertEquals(0, Variable.totalNativeMemoryUsage());
  }
}
