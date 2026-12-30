// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/system/LinearSystemUtil.hpp"

#include <Eigen/Core>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("LinearSystemUtilTest IsStabilizable", "[wpimath]") {
  Eigen::Matrix<double, 2, 1> B1{0, 1};

  // First eigenvalue is uncontrollable and unstable.
  // Second eigenvalue is controllable and stable.
  CHECK_FALSE((wpi::math::IsStabilizable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{1.2, 0}, {0, 0.5}}, B1)));

  // First eigenvalue is uncontrollable and marginally stable.
  // Second eigenvalue is controllable and stable.
  CHECK_FALSE((wpi::math::IsStabilizable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{1, 0}, {0, 0.5}}, B1)));

  // First eigenvalue is uncontrollable and stable.
  // Second eigenvalue is controllable and stable.
  CHECK((wpi::math::IsStabilizable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0.2, 0}, {0, 0.5}}, B1)));

  // First eigenvalue is uncontrollable and stable.
  // Second eigenvalue is controllable and unstable.
  CHECK((wpi::math::IsStabilizable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0.2, 0}, {0, 1.2}}, B1)));

  // Controllable stable complex eigenvalues (i and -i)
  CHECK((wpi::math::IsStabilizable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0, 1}, {-1, 0}}, B1)));

  Eigen::Matrix<double, 2, 1> B2{0, 0};

  // Uncontrollable stable complex eigenvalues (i and -i)
  CHECK_FALSE((wpi::math::IsStabilizable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0, 1}, {-1, 0}}, B2)));

  // Uncontrollable stable complex eigenvalues (0.5 + √(3)/2i and 0.5 - √(3)/2i)
  CHECK_FALSE((wpi::math::IsStabilizable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0, -1}, {1, 1}}, B2)));
}

TEST_CASE("LinearSystemUtilTest IsDetectable", "[wpimath]") {
  Eigen::Matrix<double, 1, 2> C1{0, 1};

  // First eigenvalue is unobservable and unstable.
  // Second eigenvalue is observable and stable.
  CHECK_FALSE((wpi::math::IsDetectable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{1.2, 0}, {0, 0.5}}, C1)));

  // First eigenvalue is unobservable and marginally stable.
  // Second eigenvalue is observable and stable.
  CHECK_FALSE((wpi::math::IsDetectable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{1, 0}, {0, 0.5}}, C1)));

  // First eigenvalue is unobservable and stable.
  // Second eigenvalue is observable and stable.
  CHECK((wpi::math::IsDetectable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0.2, 0}, {0, 0.5}}, C1)));

  // First eigenvalue is unobservable and stable.
  // Second eigenvalue is observable and unstable.
  CHECK((wpi::math::IsDetectable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0.2, 0}, {0, 1.2}}, C1)));

  // Detectable stable complex eigenvalues (i and -i)
  CHECK((wpi::math::IsDetectable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0, 1}, {-1, 0}}, C1)));

  Eigen::Matrix<double, 1, 2> C2{0, 0};

  // Undetectable stable complex eigenvalues (i and -i)
  CHECK_FALSE((wpi::math::IsDetectable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0, 1}, {-1, 0}}, C2)));

  // Undetectable stable complex eigenvalues (0.5 + √(3)/2i and 0.5 - √(3)/2i)
  CHECK_FALSE((wpi::math::IsDetectable<2, 1>(
      Eigen::Matrix<double, 2, 2>{{0, -1}, {1, 1}}, C2)));
}

TEST_CASE("LinearSystemUtilTest EigenvalueTolerance", "[wpimath]") {
  const Eigen::Vector2d B{0.0, 1.0};

  // Uncontrollable eigenvalues within roundoff error of the unit circle are
  // treated as being on it
  for (double sign : {-1.0, 1.0}) {
    const Eigen::Matrix2d A1{{sign * (1.0 - 1e-10), 0.0}, {0.0, 0.5}};
    CHECK_FALSE((wpi::math::IsStabilizable<2, 1>(A1, B)));
    CHECK_FALSE((wpi::math::IsDetectable<2, 1>(A1, B.transpose())));

    const Eigen::Matrix2d A2{{sign * (1.0 - 1e-8), 0.0}, {0.0, 0.5}};
    CHECK((wpi::math::IsStabilizable<2, 1>(A2, B)));
    CHECK((wpi::math::IsDetectable<2, 1>(A2, B.transpose())));
  }
}

TEST_CASE("LinearSystemUtilTest InputScaleInvariance", "[wpimath]") {
  // Double integrator
  const Eigen::Matrix2d A{{1.0, 0.02}, {0.0, 1.0}};

  // The inputs' units (e.g., millivolts instead of volts) shouldn't matter
  for (double scale : {1e-3, 1.0, 1e3}) {
    CAPTURE(scale);

    // Driven through velocity
    const Eigen::Vector2d B1{0.0, scale};
    CHECK((wpi::math::IsStabilizable<2, 1>(A, B1)));
    CHECK((wpi::math::IsDetectable<2, 1>(A.transpose(), B1.transpose())));

    // Driven through position
    const Eigen::Vector2d B2{scale, 0.0};
    CHECK_FALSE((wpi::math::IsStabilizable<2, 1>(A, B2)));
    CHECK_FALSE((wpi::math::IsDetectable<2, 1>(A.transpose(), B2.transpose())));
  }
}

TEST_CASE("LinearSystemUtilTest UncontrollableSum", "[wpimath]") {
  // Each input moves two adjacent states in opposite directions, so the
  // marginally stable sum of the states is uncontrollable. Test several sizes
  // because the rank's roundoff error grows with the number of states.
  for (int states = 2; states <= 8; ++states) {
    CAPTURE(states);

    const Eigen::MatrixXd A =
        0.5 * Eigen::MatrixXd::Identity(states, states) +
        Eigen::MatrixXd::Constant(states, states, 0.5 / states);
    Eigen::MatrixXd B = Eigen::MatrixXd::Zero(states, states - 1);
    B.diagonal().setConstant(1.0);
    B.diagonal<-1>().setConstant(-1.0);

    CHECK_FALSE(
        (wpi::math::IsStabilizable<Eigen::Dynamic, Eigen::Dynamic>(A, B)));
  }
}

TEST_CASE("LinearSystemUtilTest ReflectedUnstableMode", "[wpimath]") {
  // The last mode is unstable or marginally stable and the rest are stable. It
  // can affect the other modes, but they can't affect it, so the system is
  // stabilizable if and only if the input affects it. A reflection spreads the
  // modes across every state, which makes the rank test subject to roundoff
  // error.
  for (int states = 2; states <= 8; ++states) {
    const Eigen::MatrixXd T =
        Eigen::MatrixXd::Identity(states, states) -
        Eigen::MatrixXd::Constant(states, states, 2.0 / states);

    for (double eigenvalue : {-1.1, -1.0, 1.0, 1.1}) {
      for (double coupling : {0.0, 0.5}) {
        Eigen::MatrixXd A = Eigen::MatrixXd::Zero(states, states);
        A.triangularView<Eigen::StrictlyUpper>().setConstant(coupling);
        A.diagonal() = Eigen::VectorXd::LinSpaced(states, -0.5, 0.5);
        A(states - 1, states - 1) = eigenvalue;
        A = (T * A * T.transpose()).eval();

        for (double scale : {1e-3, 1e-2, 1e-1, 1.0, 1e1, 1e2, 1e3}) {
          CAPTURE(states, eigenvalue, coupling, scale);

          Eigen::MatrixXd B = Eigen::MatrixXd::Constant(states, 1, scale);
          const Eigen::MatrixXd B1 = T * B;
          CHECK((wpi::math::IsStabilizable<Eigen::Dynamic, Eigen::Dynamic>(
              A, B1)));
          CHECK((wpi::math::IsDetectable<Eigen::Dynamic, Eigen::Dynamic>(
              A.transpose(), B1.transpose())));

          B(states - 1, 0) = 0.0;
          const Eigen::MatrixXd B2 = T * B;
          CHECK_FALSE(
              (wpi::math::IsStabilizable<Eigen::Dynamic, Eigen::Dynamic>(A,
                                                                         B2)));
          CHECK_FALSE((wpi::math::IsDetectable<Eigen::Dynamic, Eigen::Dynamic>(
              A.transpose(), B2.transpose())));
        }
      }
    }
  }
}
