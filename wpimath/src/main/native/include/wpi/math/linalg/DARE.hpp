// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cmath>
#include <expected>
#include <string_view>

#include <Eigen/Cholesky>
#include <Eigen/Core>
#include <Eigen/Eigenvalues>
#include <Eigen/LU>

#include "wpi/math/system/LinearSystemUtil.hpp"

namespace wpi::math {

/**
 * Errors the DARE solver can encounter.
 */
enum class DAREError {
  /// Q was not symmetric.
  QNotSymmetric,
  /// Q was not positive semidefinite.
  QNotPositiveSemidefinite,
  /// R was not symmetric.
  RNotSymmetric,
  /// R was not positive definite.
  RNotPositiveDefinite,
  /// (A, B) pair was not stabilizable.
  ABNotStabilizable,
  /// (A, C) pair where Q = CᵀC was not detectable.
  ACNotDetectable,
  /// Solver did not converge to a stabilizing solution.
  DidNotConverge,
};

/**
 * Converts the given DAREError enum to a string.
 */
constexpr std::string_view to_string(const DAREError& error) {
  switch (error) {
    case DAREError::QNotSymmetric:
      return "Q was not symmetric.";
    case DAREError::QNotPositiveSemidefinite:
      return "Q was not positive semidefinite.";
    case DAREError::RNotSymmetric:
      return "R was not symmetric.";
    case DAREError::RNotPositiveDefinite:
      return "R was not positive definite.";
    case DAREError::ABNotStabilizable:
      return "(A, B) pair was not stabilizable.";
    case DAREError::ACNotDetectable:
      return "(A, C) pair where Q = CᵀC was not detectable.";
    case DAREError::DidNotConverge:
      return "DARE solver did not converge to a stabilizing solution.";
  }

  return "";
}

namespace detail {

/**
 * Computes the unique stabilizing solution X to the discrete-time algebraic
 * Riccati equation:
 *
 *   AᵀXA − X − AᵀXB(BᵀXB + R)⁻¹BᵀXA + Q = 0
 *
 * This internal function skips expensive precondition checks for increased
 * performance. The solver may return an incorrect solution or fail to converge
 * if any of the following occur:
 * <ul>
 *   <li>Q isn't symmetric positive semidefinite</li>
 *   <li>R isn't symmetric positive definite</li>
 *   <li>The (A, B) pair isn't stabilizable</li>
 *   <li>The (A, C) pair where Q = CᵀC isn't detectable</li>
 * </ul>
 * Only use this function if you're sure the preconditions are met.
 *
 * @tparam States Number of states.
 * @tparam Inputs Number of inputs.
 * @param A The system matrix.
 * @param B The input matrix.
 * @param Q The state cost matrix.
 * @param R_llt The LLT decomposition of the input cost matrix.
 * @param requireConvergence Whether to return an error if the solver doesn't
 *   converge. If false, the approximate finite-horizon cost-to-go is returned
 *   instead if it's finite.
 * @return Solution to the DARE on success, or DAREError::DidNotConverge on
 *   failure.
 */
template <int States, int Inputs>
std::expected<Eigen::Matrix<double, States, States>, DAREError> DARE(
    const Eigen::Matrix<double, States, States>& A,
    const Eigen::Matrix<double, States, Inputs>& B,
    const Eigen::Matrix<double, States, States>& Q,
    const Eigen::LLT<Eigen::Matrix<double, Inputs, Inputs>>& R_llt,
    bool requireConvergence) {
  using StateMatrix = Eigen::Matrix<double, States, States>;

  // Implements SDA algorithm on p. 5 of [1] (initial A, G, H are from (4)).
  //
  // [1] E. K.-W. Chu, H.-Y. Fan, W.-W. Lin & C.-S. Wang "Structure-Preserving
  //     Algorithms for Periodic Discrete-Time Algebraic Riccati Equations",
  //     International Journal of Control, 77:8, 767-788, 2004.
  //     DOI: 10.1080/00207170410001714988

  // Hₖ is the optimal cost-to-go matrix over a horizon of 2ᵏ timesteps, so
  // solutions typically converge in fewer than 40 iterations. If it takes much
  // longer, roundoff error is preventing convergence or a stabilizing solution
  // doesn't exist.
  constexpr int MAX_ITERATIONS = 100;

  // A₀ = A
  // G₀ = BR⁻¹Bᵀ
  // H₀ = Q
  StateMatrix A_k = A;
  StateMatrix G_k = B * R_llt.solve(B.transpose());
  StateMatrix H_k;
  StateMatrix H_k1 = Q;

  for (int i = 0; i < MAX_ITERATIONS; ++i) {
    H_k = H_k1;

    // W = I + GₖHₖ
    auto W_solver =
        (StateMatrix::Identity(H_k.rows(), H_k.cols()) + G_k * H_k).lu();

    // Solve WV₁ = Aₖ for V₁
    StateMatrix V_1 = W_solver.solve(A_k);

    // Solve V₂Wᵀ = Gₖ for V₂ (see wpimath/docs/LinalgIdentities.md)
    //
    // V₂ = Gₖ / Wᵀ
    // V₂ = (W \ Gₖᵀ)ᵀ
    // V₂ = W \ Gₖ since Gₖ and V₂ are symmetric
    StateMatrix V_2 = W_solver.solve(G_k);

    // Gₖ₊₁ = Gₖ + AₖV₂Aₖᵀ
    // Hₖ₊₁ = Hₖ + V₁ᵀHₖAₖ
    // Aₖ₊₁ = AₖV₁
    G_k += A_k * V_2 * A_k.transpose();
    H_k1 = H_k + V_1.transpose() * H_k * A_k;
    A_k *= V_1;

    // Eigen 5.0.1 and older's stableNorm() fails an assertion in debug builds
    // for fixed-size matrices, and only reads the first column in release
    // builds for expressions of them. Reshaping to a vector avoids both.
    //
    // TODO: Remove `reshaped()` workaround after the next Eigen release
    //
    // Stop if the solution diverged, and discard the non-finite iterate
    double H_k1_norm = H_k1.reshaped().stableNorm();
    if (!std::isfinite(H_k1_norm)) {
      H_k1 = H_k;
      break;
    }

    // Converged when |Hₖ₊₁ − Hₖ| ≤ ε |Hₖ₊₁|
    if ((H_k1 - H_k).reshaped().stableNorm() <= 1e-10 * H_k1_norm) {
      return H_k1;
    }
  }

  // If the DARE hasn't converged, return the approximate finite-horizon
  // cost-to-go
  if (!requireConvergence && H_k1.allFinite()) {
    return H_k1;
  }

  return std::unexpected{DAREError::DidNotConverge};
}

/**
 * Returns true if the DARE solution X stabilizes the system.
 *
 * If the (A, B) pair is close to unstabilizable or the (A, C) pair is close to
 * undetectable, roundoff error can make the solver converge to a solution that
 * leaves the closed-loop system unstable.
 *
 * @tparam States Number of states.
 * @tparam Inputs Number of inputs.
 * @param A The system matrix.
 * @param B The input matrix.
 * @param R The input cost matrix.
 * @param X The DARE solution.
 */
template <int States, int Inputs>
bool IsStabilizing(const Eigen::Matrix<double, States, States>& A,
                   const Eigen::Matrix<double, States, Inputs>& B,
                   const Eigen::Matrix<double, Inputs, Inputs>& R,
                   const Eigen::Matrix<double, States, States>& X) {
  // R̄ = BᵀXB + R
  // K = R̄⁻¹BᵀXA
  Eigen::Matrix<double, Inputs, Inputs> R_bar = B.transpose() * X * B + R;
  auto R_bar_llt = R_bar.llt();

  // Roundoff error can make R̄ singular if R is much smaller than BᵀXB
  if (R_bar_llt.info() != Eigen::Success) {
    return false;
  }

  Eigen::Matrix<double, Inputs, States> K =
      R_bar_llt.solve(B.transpose() * X * A);
  Eigen::Matrix<double, States, States> A_cl = A - B * K;

  // EigenSolver asserts if the matrix isn't finite
  if (!A_cl.allFinite()) {
    return false;
  }

  Eigen::EigenSolver<Eigen::Matrix<double, States, States>> es{A_cl, false};

  // Roundoff error can move an eigenvalue on the unit circle slightly inside
  // it. This matches the tolerance in IsStabilizable().
  return es.eigenvalues().cwiseAbs().maxCoeff() < 1.0 - 1e-9;
}

}  // namespace detail

/**
 * Computes the unique stabilizing solution X to the discrete-time algebraic
 * Riccati equation:
 *
 *   AᵀXA − X − AᵀXB(BᵀXB + R)⁻¹BᵀXA + Q = 0
 *
 * The solver may fail to converge even though a solution exists if (A, B) is
 * barely stabilizable, (A, C) is barely detectable, or the elements of Q and R
 * span many orders of magnitude.
 *
 * @tparam States Number of states.
 * @tparam Inputs Number of inputs.
 * @param A The system matrix.
 * @param B The input matrix.
 * @param Q The state cost matrix.
 * @param R The input cost matrix.
 * @param checkPreconditions Whether to check preconditions (30% less time if
 *   user is sure preconditions are already met). If false and the solver
 *   doesn't converge, this returns the approximate finite-horizon cost-to-go
 *   instead of an error if it's finite.
 * @return Solution to the DARE on success, or DAREError on failure.
 */
template <int States, int Inputs>
std::expected<Eigen::Matrix<double, States, States>, DAREError> DARE(
    const Eigen::Matrix<double, States, States>& A,
    const Eigen::Matrix<double, States, Inputs>& B,
    const Eigen::Matrix<double, States, States>& Q,
    const Eigen::Matrix<double, Inputs, Inputs>& R,
    bool checkPreconditions = true) {
  if (checkPreconditions) {
    // Require R be symmetric
    if ((R - R.transpose()).norm() > 1e-10) {
      return std::unexpected{DAREError::RNotSymmetric};
    }
  }

  // Require R be positive definite
  auto R_llt = R.llt();
  if (R_llt.info() != Eigen::Success) {
    return std::unexpected{DAREError::RNotPositiveDefinite};
  }

  if (checkPreconditions) {
    // Require Q be symmetric
    if ((Q - Q.transpose()).norm() > 1e-10) {
      return std::unexpected{DAREError::QNotSymmetric};
    }

    // Require Q be positive semidefinite
    //
    // If Q is a symmetric matrix with a decomposition LDLᵀ, the number of
    // positive, negative, and zero diagonal entries in D equals the number of
    // positive, negative, and zero eigenvalues respectively in Q (see
    // https://en.wikipedia.org/wiki/Sylvester's_law_of_inertia).
    //
    // Therefore, D having no negative diagonal entries is sufficient to prove Q
    // is positive semidefinite.
    auto Q_ldlt = Q.ldlt();
    if (Q_ldlt.info() != Eigen::Success ||
        (Q_ldlt.vectorD().array() < 0.0).any()) {
      return std::unexpected{DAREError::QNotPositiveSemidefinite};
    }

    // Require (A, B) pair be stabilizable
    if (!IsStabilizable<States, Inputs>(A, B)) {
      return std::unexpected{DAREError::ABNotStabilizable};
    }

    // Require (A, C) pair be detectable where Q = CᵀC
    //
    // Q = CᵀC = PᵀLDLᵀP
    // C = √(D)LᵀP
    Eigen::Matrix<double, States, States> C =
        Q_ldlt.vectorD().cwiseSqrt().asDiagonal() *
        Eigen::Matrix<double, States, States>{Q_ldlt.matrixL().transpose()} *
        Q_ldlt.transpositionsP();

    if (!IsDetectable<States, States>(A, C)) {
      return std::unexpected{DAREError::ACNotDetectable};
    }
  }

  auto X = detail::DARE<States, Inputs>(A, B, Q, R_llt, checkPreconditions);
  if (checkPreconditions && X &&
      !detail::IsStabilizing<States, Inputs>(A, B, R, X.value())) {
    return std::unexpected{DAREError::DidNotConverge};
  }
  return X;
}

/**
Computes the unique stabilizing solution X to the discrete-time algebraic
Riccati equation:

  AᵀXA − X − (AᵀXB + N)(BᵀXB + R)⁻¹(BᵀXA + Nᵀ) + Q = 0

This is equivalent to solving the original DARE:

  A₂ᵀXA₂ − X − A₂ᵀXB(BᵀXB + R)⁻¹BᵀXA₂ + Q₂ = 0

where A₂ and Q₂ are a change of variables:

  A₂ = A − BR⁻¹Nᵀ and Q₂ = Q − NR⁻¹Nᵀ

This overload of the DARE is useful for finding the control law uₖ that
minimizes the following cost function subject to xₖ₊₁ = Axₖ + Buₖ.

@verbatim
    ∞ [xₖ]ᵀ[Q  N][xₖ]
J = Σ [uₖ] [Nᵀ R][uₖ] ΔT
   k=0
@endverbatim

This is a more general form of the following. The linear-quadratic regulator
is the feedback control law uₖ that minimizes the following cost function
subject to xₖ₊₁ = Axₖ + Buₖ:

@verbatim
    ∞
J = Σ (xₖᵀQxₖ + uₖᵀRuₖ) ΔT
   k=0
@endverbatim

This can be refactored as:

@verbatim
    ∞ [xₖ]ᵀ[Q 0][xₖ]
J = Σ [uₖ] [0 R][uₖ] ΔT
   k=0
@endverbatim

The solver may fail to converge even though a solution exists if (A₂, B) is
barely stabilizable, (A₂, C) is barely detectable, or the elements of Q₂ and R
span many orders of magnitude.

@tparam States Number of states.
@tparam Inputs Number of inputs.
@param A The system matrix.
@param B The input matrix.
@param Q The state cost matrix.
@param R The input cost matrix.
@param N The state-input cross cost matrix.
@param checkPreconditions Whether to check preconditions (30% less time if user
  is sure preconditions are already met). If false and the solver doesn't
  converge, this returns the approximate finite-horizon cost-to-go instead of an
  error if it's finite.
@return Solution to the DARE on success, or DAREError on failure.
*/
template <int States, int Inputs>
std::expected<Eigen::Matrix<double, States, States>, DAREError> DARE(
    const Eigen::Matrix<double, States, States>& A,
    const Eigen::Matrix<double, States, Inputs>& B,
    const Eigen::Matrix<double, States, States>& Q,
    const Eigen::Matrix<double, Inputs, Inputs>& R,
    const Eigen::Matrix<double, States, Inputs>& N,
    bool checkPreconditions = true) {
  if (checkPreconditions) {
    // Require R be symmetric
    if ((R - R.transpose()).norm() > 1e-10) {
      return std::unexpected{DAREError::RNotSymmetric};
    }
  }

  // Require R be positive definite
  auto R_llt = R.llt();
  if (R_llt.info() != Eigen::Success) {
    return std::unexpected{DAREError::RNotPositiveDefinite};
  }

  // This is a change of variables to make the DARE that includes Q, R, and N
  // cost matrices fit the form of the DARE that includes only Q and R cost
  // matrices.
  //
  // This is equivalent to solving the original DARE:
  //
  //   A₂ᵀXA₂ − X − A₂ᵀXB(BᵀXB + R)⁻¹BᵀXA₂ + Q₂ = 0
  //
  // where A₂ and Q₂ are a change of variables:
  //
  //   A₂ = A − BR⁻¹Nᵀ and Q₂ = Q − NR⁻¹Nᵀ
  Eigen::Matrix<double, Inputs, States> Rinv_NT = R_llt.solve(N.transpose());
  Eigen::Matrix<double, States, States> A_2 = A - B * Rinv_NT;
  Eigen::Matrix<double, States, States> Q_2 = Q - N * Rinv_NT;

  if (checkPreconditions) {
    // Require Q be symmetric
    if ((Q_2 - Q_2.transpose()).norm() > 1e-10) {
      return std::unexpected{DAREError::QNotSymmetric};
    }

    // Require Q be positive semidefinite
    //
    // If Q is a symmetric matrix with a decomposition LDLᵀ, the number of
    // positive, negative, and zero diagonal entries in D equals the number of
    // positive, negative, and zero eigenvalues respectively in Q (see
    // https://en.wikipedia.org/wiki/Sylvester's_law_of_inertia).
    //
    // Therefore, D having no negative diagonal entries is sufficient to prove Q
    // is positive semidefinite.
    auto Q_ldlt = Q_2.ldlt();
    if (Q_ldlt.info() != Eigen::Success ||
        (Q_ldlt.vectorD().array() < 0.0).any()) {
      return std::unexpected{DAREError::QNotPositiveSemidefinite};
    }

    // Require (A, B) pair be stabilizable
    if (!IsStabilizable<States, Inputs>(A_2, B)) {
      return std::unexpected{DAREError::ABNotStabilizable};
    }

    // Require (A, C) pair be detectable where Q = CᵀC
    //
    // Q = CᵀC = PᵀLDLᵀP
    // C = √(D)LᵀP
    Eigen::Matrix<double, States, States> C =
        Q_ldlt.vectorD().cwiseSqrt().asDiagonal() *
        Eigen::Matrix<double, States, States>{Q_ldlt.matrixL().transpose()} *
        Q_ldlt.transpositionsP();

    if (!IsDetectable<States, States>(A_2, C)) {
      return std::unexpected{DAREError::ACNotDetectable};
    }
  }

  auto X = detail::DARE<States, Inputs>(A_2, B, Q_2, R_llt, checkPreconditions);
  if (checkPreconditions && X &&
      !detail::IsStabilizing<States, Inputs>(A_2, B, R, X.value())) {
    return std::unexpected{DAREError::DidNotConverge};
  }
  return X;
}

}  // namespace wpi::math
