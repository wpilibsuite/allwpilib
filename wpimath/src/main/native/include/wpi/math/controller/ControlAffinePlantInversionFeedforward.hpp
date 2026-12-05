// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <functional>
#include <optional>
#include <string>

#include <Eigen/QR>

#include "wpi/math/linalg/EigenCore.hpp"
#include "wpi/math/system/NumericalJacobian.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/UsageReporting.hpp"

namespace wpi::math {
namespace detail {
WPILIB_DLLEXPORT
int IncrementAndGetControlAffinePlantInversionFeedforwardInstances();
}  // namespace detail

/**
 * Constructs a control-affine plant inversion model-based feedforward from
 * given model dynamics.
 *
 * If given the vector valued function as f(x, u) where x is the state
 * vector and u is the input vector, the B matrix(continuous input matrix)
 * is calculated through a NumericalJacobian. In this case f has to be
 * control-affine (of the form f(x) + B(x)u).
 *
 * The feedforward is calculated as
 * <strong> u_ff = B<sup>+</sup> (rDot - f(x)) </strong>, where <strong>
 * B<sup>+</sup> </strong> is the pseudoinverse of B.
 *
 * If f(x, u) is given, B is recomputed at the current reference on every call
 * to Calculate(), so B may depend on the state. If B is supplied, it remains
 * constant.
 *
 * For more on the underlying math, read
 * https://file.tavsys.net/control/controls-engineering-in-frc.pdf.
 *
 * @tparam States Number of states.
 * @tparam Inputs Number of inputs.
 */
template <int States, int Inputs>
class ControlAffinePlantInversionFeedforward {
 public:
  using StateVector = Vectord<States>;
  using InputVector = Vectord<Inputs>;

  /**
   * Constructs a feedforward with given model dynamics as a function
   * of state and input.
   *
   * @param f  A vector-valued function of x, the state, and
   *           u, the input, that returns the derivative of
   *           the state vector. HAS to be control-affine
   *           (of the form f(x) + B(x)u).
   * @param dt The timestep between calls of calculate().
   */
  ControlAffinePlantInversionFeedforward(
      std::function<StateVector(const StateVector&, const InputVector&)> f,
      wpi::units::second_t dt)
      : m_dt(dt), m_f(f) {
    Reset();

    int instances = detail::
        IncrementAndGetControlAffinePlantInversionFeedforwardInstances();
    wpi::util::ReportUsage("ControlAffinePlantInversionFeedforward",
                           std::to_string(instances));
  }

  /**
   * Constructs a feedforward with given model dynamics as a function of state,
   * and the plant's B matrix(continuous input matrix).
   *
   * @param f  A vector-valued function of x, the state,
   *           that returns the derivative of the state vector.
   * @param B  Continuous input matrix of the plant being controlled.
   * @param dt The timestep between calls of calculate().
   */
  ControlAffinePlantInversionFeedforward(
      std::function<StateVector(const StateVector&)> f,
      const Matrixd<States, Inputs>& B, wpi::units::second_t dt)
      : m_B(B), m_dt(dt) {
    m_f = [=](const StateVector& x, const InputVector& u) -> StateVector {
      return f(x);
    };

    Reset();

    int instances = detail::
        IncrementAndGetControlAffinePlantInversionFeedforwardInstances();
    wpi::util::ReportUsage("ControlAffinePlantInversionFeedforward",
                           std::to_string(instances));
  }

  ControlAffinePlantInversionFeedforward(
      ControlAffinePlantInversionFeedforward&&) = default;
  ControlAffinePlantInversionFeedforward& operator=(
      ControlAffinePlantInversionFeedforward&&) = default;

  /**
   * Returns the previously calculated feedforward as an input vector.
   *
   * @return The calculated feedforward.
   */
  const InputVector& Uff() const { return m_uff; }

  /**
   * Returns an element of the previously calculated feedforward.
   *
   * @param i Row of uff.
   *
   * @return The row of the calculated feedforward.
   */
  double Uff(int i) const { return m_uff(i); }

  /**
   * Returns the current reference vector r.
   *
   * @return The current reference vector.
   */
  const StateVector& R() const { return m_r; }

  /**
   * Returns an element of the reference vector r.
   *
   * @param i Row of r.
   *
   * @return The row of the current reference vector.
   */
  double R(int i) const { return m_r(i); }

  /**
   * Resets the feedforward with a specified initial state vector.
   *
   * @param initialState The initial state vector.
   */
  void Reset(const StateVector& initialState) {
    m_r = initialState;
    m_uff.setZero();
  }

  /**
   * Resets the feedforward with a zero initial state vector.
   */
  void Reset() {
    m_r.setZero();
    m_uff.setZero();
  }

  /**
   * Calculate the feedforward with only the desired
   * future reference. This uses the internally stored "current"
   * reference.
   *
   * If this method is used the initial state of the system is the one set using
   * Reset(const StateVector&). If the initial state is not
   * set it defaults to a zero vector.
   *
   * @param nextR The reference state of the future timestep (k + dt).
   *
   * @return The calculated feedforward.
   */
  InputVector Calculate(const StateVector& nextR) {
    return Calculate(m_r, nextR);
  }

  /**
   * Calculate the feedforward with current and future reference vectors.
   *
   * @param r     The reference state of the current timestep (k).
   * @param nextR The reference state of the future timestep (k + dt).
   *
   * @return The calculated feedforward.
   */
  InputVector Calculate(const StateVector& r, const StateVector& nextR) {
    StateVector rDot = (nextR - r) / m_dt.value();

    // ṙ = f(r) + Bu
    // Bu = ṙ − f(r)
    // u = B⁺(ṙ − f(r))
    Matrixd<States, Inputs> B =
        m_B ? m_B.value()
            : NumericalJacobianU<States, States, Inputs>(m_f, r,
                                                         InputVector::Zero());
    m_uff = B.householderQr().solve(rDot - m_f(r, InputVector::Zero()));

    m_r = nextR;
    return m_uff;
  }

 private:
  /// Input matrix, or std::nullopt if it's recomputed from f(x, u) at the
  /// current reference every timestep.
  std::optional<Matrixd<States, Inputs>> m_B;

  wpi::units::second_t m_dt;

  /**
   * The model dynamics.
   */
  std::function<StateVector(const StateVector&, const InputVector&)> m_f;

  // Current reference
  StateVector m_r;

  // Computed feedforward
  InputVector m_uff;
};

}  // namespace wpi::math
