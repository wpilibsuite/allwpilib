// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <cmath>

#include <unsupported/Eigen/MatrixFunctions>

#include "wpi/math/linalg/EigenCore.hpp"
#include "wpi/units/time.hpp"

namespace wpi::math {

/**
 * Discretizes the given continuous A matrix.
 *
 * @tparam States Number of states.
 * @param contA Continuous system matrix.
 * @param dt    Discretization timestep.
 * @param discA Storage for discrete system matrix.
 */
template <int States>
void DiscretizeA(const Matrixd<States, States>& contA, wpi::units::second_t dt,
                 Matrixd<States, States>* discA) {
  // A_d = eᴬᵀ
  *discA = (contA * dt.value()).exp();
}

/**
 * Discretizes the given continuous A and B matrices.
 *
 * @tparam States Number of states.
 * @tparam Inputs Number of inputs.
 * @param contA Continuous system matrix.
 * @param contB Continuous input matrix.
 * @param dt    Discretization timestep.
 * @param discA Storage for discrete system matrix.
 * @param discB Storage for discrete input matrix.
 */
template <int States, int Inputs>
void DiscretizeAB(const Matrixd<States, States>& contA,
                  const Matrixd<States, Inputs>& contB, wpi::units::second_t dt,
                  Matrixd<States, States>* discA,
                  Matrixd<States, Inputs>* discB) {
  // M = [A  B]
  //     [0  0]
  Matrixd<States + Inputs, States + Inputs> M;
  M.template block<States, States>(0, 0) = contA;
  M.template block<States, Inputs>(0, States) = contB;
  M.template block<Inputs, States + Inputs>(States, 0).setZero();

  // ϕ = eᴹᵀ = [A_d  B_d]
  //           [ 0    I ]
  Matrixd<States + Inputs, States + Inputs> phi = (M * dt.value()).exp();

  *discA = phi.template block<States, States>(0, 0);
  *discB = phi.template block<States, Inputs>(0, States);
}

/**
 * Discretizes the given continuous A and Q matrices.
 *
 * @tparam States Number of states.
 * @param contA Continuous system matrix.
 * @param contQ Continuous process noise covariance matrix.
 * @param dt    Discretization timestep.
 * @param discA Storage for discrete system matrix.
 * @param discQ Storage for discrete process noise covariance matrix.
 */
template <int States>
void DiscretizeAQ(const Matrixd<States, States>& contA,
                  const Matrixd<States, States>& contQ, wpi::units::second_t dt,
                  Matrixd<States, States>* discA,
                  Matrixd<States, States>* discQ) {
  // Make continuous Q symmetric if it isn't already
  Matrixd<States, States> Q = (contQ + contQ.transpose()) / 2.0;

  // ϕ₁₂ below contains A_d⁻¹, which grows exponentially with |A|T. If the
  // system's poles are much faster than the timestep, rounding error in ϕ₁₂
  // overwhelms Q_d. To avoid that, discretize over h = T/2ⁿ such that |A|h < 1,
  // then double the timestep n times.
  int n = 0;
  std::frexp(contA.cwiseAbs().colwise().sum().maxCoeff() * dt.value(), &n);
  n = std::max(n, 0);
  const double h = std::ldexp(dt.value(), -n);

  // M = [−A  Q ]
  //     [ 0  Aᵀ]
  Matrixd<2 * States, 2 * States> M;
  M.template block<States, States>(0, 0) = -contA;
  M.template block<States, States>(0, States) = Q;
  M.template block<States, States>(States, 0).setZero();
  M.template block<States, States>(States, States) = contA.transpose();

  // ϕ = eᴹʰ = [A_d⁻¹  A_d⁻¹Q_d]
  //           [  0      A_dᵀ  ]
  Matrixd<2 * States, 2 * States> phi = (M * h).exp();

  // ϕ₁₂ = A_d⁻¹Q_d
  Matrixd<States, States> phi12 = phi.block(0, States, States, States);

  // ϕ₂₂ = A_dᵀ
  Matrixd<States, States> phi22 = phi.block(States, States, States, States);

  *discA = phi22.transpose();

  Q = *discA * phi12;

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
  // A_d Q_d A_dᵀ + Q_d. This only adds positive semidefinite terms, so there's
  // no cancellation.
  for (int i = 0; i < n; ++i) {
    Q += (*discA * Q * discA->transpose()).eval();
    *discA = (*discA * *discA).eval();
  }

  // Make discrete Q symmetric if it isn't already
  *discQ = (Q + Q.transpose()) / 2.0;
}

/**
 * Returns a discretized version of the provided continuous measurement noise
 * covariance matrix.
 *
 * @tparam Outputs Number of outputs.
 * @param R  Continuous measurement noise covariance matrix.
 * @param dt Discretization timestep.
 */
template <int Outputs>
Matrixd<Outputs, Outputs> DiscretizeR(const Matrixd<Outputs, Outputs>& R,
                                      wpi::units::second_t dt) {
  // R_d = 1/T R
  return R / dt.value();
}

}  // namespace wpi::math
