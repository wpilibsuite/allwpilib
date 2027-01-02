// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/system/Discretization.hpp"

#include <cmath>
#include <functional>

#include <Eigen/Eigenvalues>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/math/linalg/EigenCore.hpp"
#include "wpi/math/system/NumericalIntegration.hpp"
#include "wpi/units/time.hpp"

// Check that for a simple second-order system that we can easily analyze
// analytically,
TEST_CASE("DiscretizationTest DiscretizeA", "[wpimath]") {
  wpi::math::Matrixd<2, 2> contA{{0, 1}, {0, 0}};

  wpi::math::Vectord<2> x0{1, 1};
  wpi::math::Matrixd<2, 2> discA;

  wpi::math::DiscretizeA<2>(contA, 1_s, &discA);
  wpi::math::Vectord<2> x1Discrete = discA * x0;

  // We now have pos = vel = 1 and accel = 0, which should give us:
  wpi::math::Vectord<2> x1Truth{1.0 * x0(0) + 1.0 * x0(1),
                                0.0 * x0(0) + 1.0 * x0(1)};

  CHECK(x1Truth == x1Discrete);
}

// Check that for a simple second-order system that we can easily analyze
// analytically,
TEST_CASE("DiscretizationTest DiscretizeAB", "[wpimath]") {
  wpi::math::Matrixd<2, 2> contA{{0, 1}, {0, 0}};
  wpi::math::Matrixd<2, 1> contB{0, 1};

  wpi::math::Vectord<2> x0{1, 1};
  wpi::math::Vectord<1> u{1};
  wpi::math::Matrixd<2, 2> discA;
  wpi::math::Matrixd<2, 1> discB;

  wpi::math::DiscretizeAB<2, 1>(contA, contB, 1_s, &discA, &discB);
  wpi::math::Vectord<2> x1Discrete = discA * x0 + discB * u;

  // We now have pos = vel = accel = 1, which should give us:
  wpi::math::Vectord<2> x1Truth{1.0 * x0(0) + 1.0 * x0(1) + 0.5 * u(0),
                                0.0 * x0(0) + 1.0 * x0(1) + 1.0 * u(0)};

  CHECK(x1Truth == x1Discrete);
}

//                                               T
// Test that the discrete approximation of Q_d ≈ ∫ e^(Aτ) Q e^(Aᵀτ) dτ
//                                               0
TEST_CASE("DiscretizationTest DiscretizeSlowModelAQ", "[wpimath]") {
  wpi::math::Matrixd<2, 2> contA{{0, 1}, {0, 0}};
  wpi::math::Matrixd<2, 2> contQ{{1, 0}, {0, 1}};

  constexpr wpi::units::second_t dt = 1_s;

  //       T
  // Q_d ≈ ∫ e^(Aτ) Q e^(Aᵀτ) dτ
  //       0
  wpi::math::Matrixd<2, 2> discQIntegrated = wpi::math::Tsit5<
      std::function<wpi::math::Matrixd<2, 2>(wpi::units::second_t,
                                             const wpi::math::Matrixd<2, 2>&)>,
      wpi::math::Matrixd<2, 2>>(
      [&](wpi::units::second_t t, const wpi::math::Matrixd<2, 2>&) {
        return wpi::math::Matrixd<2, 2>((contA * t.value()).exp() * contQ *
                                        (contA.transpose() * t.value()).exp());
      },
      0_s, wpi::math::Matrixd<2, 2>::Zero(), dt);

  wpi::math::Matrixd<2, 2> discA;
  wpi::math::Matrixd<2, 2> discQ;
  wpi::math::DiscretizeAQ<2>(contA, contQ, dt, &discA, &discQ);

  UNSCOPED_INFO("Expected these to be nearly equal:\ndiscQ:\n"
                << discQ << "\ndiscQIntegrated:\n"
                << discQIntegrated);
  CHECK((discQIntegrated - discQ).norm() < 1e-10);
}

//                                               T
// Test that the discrete approximation of Q_d ≈ ∫ e^(Aτ) Q e^(Aᵀτ) dτ
//                                               0
TEST_CASE("DiscretizationTest DiscretizeFastModelAQ", "[wpimath]") {
  wpi::math::Matrixd<2, 2> contA{{0, 1}, {0, -1406.29}};
  wpi::math::Matrixd<2, 2> contQ{{0.0025, 0}, {0, 1}};

  constexpr wpi::units::second_t dt = 5_ms;

  //       T
  // Q_d = ∫ e^(Aτ) Q e^(Aᵀτ) dτ
  //       0
  wpi::math::Matrixd<2, 2> discQIntegrated = wpi::math::Tsit5<
      std::function<wpi::math::Matrixd<2, 2>(wpi::units::second_t,
                                             const wpi::math::Matrixd<2, 2>&)>,
      wpi::math::Matrixd<2, 2>>(
      [&](wpi::units::second_t t, const wpi::math::Matrixd<2, 2>&) {
        return wpi::math::Matrixd<2, 2>((contA * t.value()).exp() * contQ *
                                        (contA.transpose() * t.value()).exp());
      },
      0_s, wpi::math::Matrixd<2, 2>::Zero(), dt);

  wpi::math::Matrixd<2, 2> discA;
  wpi::math::Matrixd<2, 2> discQ;
  wpi::math::DiscretizeAQ<2>(contA, contQ, dt, &discA, &discQ);

  UNSCOPED_INFO("Expected these to be nearly equal:\ndiscQ:\n"
                << discQ << "\ndiscQIntegrated:\n"
                << discQIntegrated);
  CHECK((discQIntegrated - discQ).norm() < 1e-5);
}

// Test that Q_d is accurate when the model's fastest pole is much faster than
// the timestep. e^(-Aᵀdt) is so large here that computing Q_d directly from one
// matrix exponential over dt loses all precision.
TEST_CASE("DiscretizationTest DiscretizeStiffModelAQ", "[wpimath]") {
  constexpr double a = -3000.0;
  constexpr double q0 = 0.0025;
  constexpr double q1 = 1.0;
  constexpr wpi::units::second_t dt = 20_ms;

  wpi::math::Matrixd<2, 2> contA{{0, 1}, {0, a}};
  wpi::math::Matrixd<2, 2> contQ{{q0, 0}, {0, q1}};

  // e^(Aτ) = [1  (e^(aτ) − 1)/a]
  //          [0      e^(aτ)    ]
  //
  // so Q_d = ∫ e^(Aτ) Q e^(Aᵀτ) dτ from 0 to T has a closed-form solution
  const double T = dt.value();
  const double I1 = std::expm1(a * T) / a;
  const double I2 = std::expm1(2.0 * a * T) / (2.0 * a);
  const double q01 = q1 * (I2 - I1) / a;
  wpi::math::Matrixd<2, 2> discATruth{{1, I1}, {0, std::exp(a * T)}};
  wpi::math::Matrixd<2, 2> discQTruth{
      {q0 * T + q1 * (I2 - 2.0 * I1 + T) / (a * a), q01}, {q01, q1 * I2}};

  wpi::math::Matrixd<2, 2> discA;
  wpi::math::Matrixd<2, 2> discQ;
  wpi::math::DiscretizeAQ<2>(contA, contQ, dt, &discA, &discQ);

  UNSCOPED_INFO("Expected these to be nearly equal:\ndiscQ:\n"
                << discQ << "\ndiscQTruth:\n"
                << discQTruth);
  CHECK((discATruth - discA).norm() < 1e-12);
  CHECK((discQTruth - discQ).norm() < 1e-12 * discQTruth.norm());
}

// Test that DiscretizeR() works
TEST_CASE("DiscretizationTest DiscretizeR", "[wpimath]") {
  wpi::math::Matrixd<2, 2> contR{{2.0, 0.0}, {0.0, 1.0}};
  wpi::math::Matrixd<2, 2> discRTruth{{4.0, 0.0}, {0.0, 2.0}};

  wpi::math::Matrixd<2, 2> discR = wpi::math::DiscretizeR<2>(contR, 500_ms);

  UNSCOPED_INFO("Expected these to be nearly equal:\ndiscR:\n"
                << discR << "\ndiscRTruth:\n"
                << discRTruth);
  CHECK((discRTruth - discR).norm() < 1e-10);
}
