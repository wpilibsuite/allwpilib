// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.optimization;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.function.Function;
import org.wpilib.math.optimization.solver.ExitStatus;
import org.wpilib.util.ErrorMessages;

/** Solves an optimization problem from different starting points in parallel. */
public final class Multistart {
  private Multistart() {
    throw new UnsupportedOperationException("This is a utility class!");
  }

  /**
   * Solves an optimization problem from different starting points in parallel, then returns the
   * solution with the lowest cost.
   *
   * <p>Each solve is performed on a separate thread. Solutions from successful solves are always
   * preferred over solutions from unsuccessful solves, and cost (lower is better) is the tiebreaker
   * between successful solves.
   *
   * @param <DecisionVariables> The type containing the decision variable initial guess.
   * @param solve A user-provided function that takes a decision variable initial guess and returns
   *     a MultistartResult.
   * @param initialGuesses A list of decision variable initial guesses to try.
   * @return The best solution.
   * @throws IllegalArgumentException if initialGuesses is empty.
   */
  public static <DecisionVariables> MultistartResult<DecisionVariables> multistart(
      Function<DecisionVariables, MultistartResult<DecisionVariables>> solve,
      List<DecisionVariables> initialGuesses) {
    ErrorMessages.requireNonNullParam(solve, "solve", "multistart");
    ErrorMessages.requireNonNullParam(initialGuesses, "initialGuesses", "multistart");
    if (initialGuesses.isEmpty()) {
      throw new IllegalArgumentException("initialGuesses must be non-empty");
    }

    var results = new ArrayList<MultistartResult<DecisionVariables>>(initialGuesses.size());

    // Platform threads are required because Sleipnir's native memory pools are thread-local, and a
    // virtual thread can migrate between carrier threads.
    try (var executor = Executors.newFixedThreadPool(initialGuesses.size())) {
      var futures = new ArrayList<Future<MultistartResult<DecisionVariables>>>();
      for (var initialGuess : initialGuesses) {
        futures.add(executor.submit(() -> solve.apply(initialGuess)));
      }

      for (var future : futures) {
        results.add(future.get());
      }
    } catch (ExecutionException e) {
      if (e.getCause() instanceof RuntimeException cause) {
        throw cause;
      }
      if (e.getCause() instanceof Error cause) {
        throw cause;
      }
      throw new IllegalStateException(e.getCause());
    } catch (InterruptedException e) {
      Thread.currentThread().interrupt();
      throw new IllegalStateException("Interrupted while waiting for solves to finish", e);
    }

    // Prioritize successful solve, otherwise prioritize solution with lower cost
    return results.stream()
        .min(
            Comparator.<MultistartResult<DecisionVariables>, Boolean>comparing(
                    result -> result.status() != ExitStatus.SUCCESS)
                .thenComparingDouble(MultistartResult::cost))
        .orElseThrow();
  }
}
