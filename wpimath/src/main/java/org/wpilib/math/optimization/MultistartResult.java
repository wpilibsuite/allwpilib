// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.optimization;

import org.wpilib.math.optimization.solver.ExitStatus;

/**
 * The result of a multistart solve.
 *
 * @param <DecisionVariables> The type containing the decision variable initial guess.
 * @param status The solver exit status.
 * @param cost The solution's cost.
 * @param variables The decision variables.
 */
public record MultistartResult<DecisionVariables>(
    ExitStatus status, double cost, DecisionVariables variables) {}
