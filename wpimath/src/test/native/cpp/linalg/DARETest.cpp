// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/linalg/DARE.hpp"

#include <cmath>
#include <expected>
#include <limits>

#include <Eigen/Cholesky>
#include <Eigen/Core>
#include <Eigen/Eigenvalues>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/math/TestAssertions.hpp"
#include "wpi/math/linalg/EigenCore.hpp"

// 2x1
extern template std::expected<Eigen::Matrix<double, 2, 2>, wpi::math::DAREError>
wpi::math::DARE<2, 1>(const Eigen::Matrix<double, 2, 2>& A,
                      const Eigen::Matrix<double, 2, 1>& B,
                      const Eigen::Matrix<double, 2, 2>& Q,
                      const Eigen::Matrix<double, 1, 1>& R,
                      bool checkPreconditions);
extern template std::expected<Eigen::Matrix<double, 2, 2>, wpi::math::DAREError>
wpi::math::DARE<2, 1>(const Eigen::Matrix<double, 2, 2>& A,
                      const Eigen::Matrix<double, 2, 1>& B,
                      const Eigen::Matrix<double, 2, 2>& Q,
                      const Eigen::Matrix<double, 1, 1>& R,
                      const Eigen::Matrix<double, 2, 1>& N,
                      bool checkPreconditions);

// 4x1
extern template std::expected<Eigen::Matrix<double, 4, 4>, wpi::math::DAREError>
wpi::math::DARE<4, 1>(const Eigen::Matrix<double, 4, 4>& A,
                      const Eigen::Matrix<double, 4, 1>& B,
                      const Eigen::Matrix<double, 4, 4>& Q,
                      const Eigen::Matrix<double, 1, 1>& R,
                      bool checkPreconditions);
extern template std::expected<Eigen::Matrix<double, 4, 4>, wpi::math::DAREError>
wpi::math::DARE<4, 1>(const Eigen::Matrix<double, 4, 4>& A,
                      const Eigen::Matrix<double, 4, 1>& B,
                      const Eigen::Matrix<double, 4, 4>& Q,
                      const Eigen::Matrix<double, 1, 1>& R,
                      const Eigen::Matrix<double, 4, 1>& N,
                      bool checkPreconditions);

// 2x2
extern template std::expected<Eigen::Matrix<double, 2, 2>, wpi::math::DAREError>
wpi::math::DARE<2, 2>(const Eigen::Matrix<double, 2, 2>& A,
                      const Eigen::Matrix<double, 2, 2>& B,
                      const Eigen::Matrix<double, 2, 2>& Q,
                      const Eigen::Matrix<double, 2, 2>& R,
                      bool checkPreconditions);
extern template std::expected<Eigen::Matrix<double, 2, 2>, wpi::math::DAREError>
wpi::math::DARE<2, 2>(const Eigen::Matrix<double, 2, 2>& A,
                      const Eigen::Matrix<double, 2, 2>& B,
                      const Eigen::Matrix<double, 2, 2>& Q,
                      const Eigen::Matrix<double, 2, 2>& R,
                      const Eigen::Matrix<double, 2, 2>& N,
                      bool checkPreconditions);

// 2x3
extern template std::expected<Eigen::Matrix<double, 2, 2>, wpi::math::DAREError>
wpi::math::DARE<2, 3>(const Eigen::Matrix<double, 2, 2>& A,
                      const Eigen::Matrix<double, 2, 3>& B,
                      const Eigen::Matrix<double, 2, 2>& Q,
                      const Eigen::Matrix<double, 3, 3>& R,
                      bool checkPreconditions);
extern template std::expected<Eigen::Matrix<double, 2, 2>, wpi::math::DAREError>
wpi::math::DARE<2, 3>(const Eigen::Matrix<double, 2, 2>& A,
                      const Eigen::Matrix<double, 2, 3>& B,
                      const Eigen::Matrix<double, 2, 2>& Q,
                      const Eigen::Matrix<double, 3, 3>& R,
                      const Eigen::Matrix<double, 2, 3>& N,
                      bool checkPreconditions);

void ExpectMatrixEqual(const Eigen::MatrixXd& lhs, const Eigen::MatrixXd& rhs,
                       double tolerance) {
  for (int row = 0; row < lhs.rows(); ++row) {
    for (int col = 0; col < lhs.cols(); ++col) {
      UNSCOPED_INFO("row = " << row << ", col = " << col << "\nlhs:\n"
                             << lhs << "\nrhs:\n"
                             << rhs);
      CHECK_NEAR(lhs(row, col), rhs(row, col), tolerance);
    }
  }
}

void ExpectPositiveSemidefinite(const Eigen::MatrixXd& X) {
  Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> eigX{X};
  CHECK(eigX.info() == Eigen::Success);

  for (int i = 0; i < X.rows(); ++i) {
    CHECK(eigX.eigenvalues()[i] >= 0.0);
  }
}

void ExpectDARESolution(const Eigen::Ref<const Eigen::MatrixXd>& A,
                        const Eigen::Ref<const Eigen::MatrixXd>& B,
                        const Eigen::Ref<const Eigen::MatrixXd>& Q,
                        const Eigen::Ref<const Eigen::MatrixXd>& R,
                        const Eigen::Ref<const Eigen::MatrixXd>& X) {
  // Check that X is the solution to the DARE
  // Y = AᵀXA − X − AᵀXB(BᵀXB + R)⁻¹BᵀXA + Q = 0
  Eigen::MatrixXd Y =
      A.transpose() * X * A - X -
      A.transpose() * X * B *
          (B.transpose() * X * B + R).llt().solve(B.transpose() * X * A) +
      Q;
  ExpectMatrixEqual(Y, Eigen::MatrixXd::Zero(X.rows(), X.cols()), 1e-10);
}

void ExpectDARESolution(const Eigen::Ref<const Eigen::MatrixXd>& A,
                        const Eigen::Ref<const Eigen::MatrixXd>& B,
                        const Eigen::Ref<const Eigen::MatrixXd>& Q,
                        const Eigen::Ref<const Eigen::MatrixXd>& R,
                        const Eigen::Ref<const Eigen::MatrixXd>& N,
                        const Eigen::Ref<const Eigen::MatrixXd>& X) {
  // Check that X is the solution to the DARE
  // Y = AᵀXA − X − (AᵀXB + N)(BᵀXB + R)⁻¹(BᵀXA + Nᵀ) + Q = 0
  Eigen::MatrixXd Y = A.transpose() * X * A - X -
                      (A.transpose() * X * B + N) *
                          (B.transpose() * X * B + R)
                              .llt()
                              .solve(B.transpose() * X * A + N.transpose()) +
                      Q;
  ExpectMatrixEqual(Y, Eigen::MatrixXd::Zero(X.rows(), X.cols()), 1e-10);
}

TEST_CASE("DARETest NonInvertibleA ABQR", "[wpimath]") {
  // Example 2 of "On the Numerical Solution of the Discrete-Time Algebraic
  // Riccati Equation"

  wpi::math::Matrixd<4, 4> A{
      {0.5, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}, {0, 0, 0, 0}};
  wpi::math::Matrixd<4, 1> B{{0}, {0}, {0}, {1}};
  wpi::math::Matrixd<4, 4> Q{
      {1, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};
  wpi::math::Matrixd<1, 1> R{0.25};

  auto ret = wpi::math::DARE<4, 1>(A, B, Q, R);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, X);
}

TEST_CASE("DARETest NonInvertibleA ABQRN", "[wpimath]") {
  // Example 2 of "On the Numerical Solution of the Discrete-Time Algebraic
  // Riccati Equation"

  wpi::math::Matrixd<4, 4> A{
      {0.5, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}, {0, 0, 0, 0}};
  wpi::math::Matrixd<4, 1> B{{0}, {0}, {0}, {1}};
  wpi::math::Matrixd<4, 4> Q{
      {1, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};
  wpi::math::Matrixd<1, 1> R{0.25};

  wpi::math::Matrixd<4, 4> Aref{
      {0.25, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}, {0, 0, 0, 0}};
  Q = (A - Aref).transpose() * Q * (A - Aref);
  R = B.transpose() * Q * B + R;
  wpi::math::Matrixd<4, 1> N = (A - Aref).transpose() * Q * B;

  auto ret = wpi::math::DARE<4, 1>(A, B, Q, R, N);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, N, X);
}

TEST_CASE("DARETest InvertibleA ABQR", "[wpimath]") {
  wpi::math::Matrixd<2, 2> A{{1, 1}, {0, 1}};
  wpi::math::Matrixd<2, 1> B{{0}, {1}};
  wpi::math::Matrixd<2, 2> Q{{1, 0}, {0, 0}};
  wpi::math::Matrixd<1, 1> R{{0.3}};

  auto ret = wpi::math::DARE<2, 1>(A, B, Q, R);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, X);
}

TEST_CASE("DARETest InvertibleA ABQRN", "[wpimath]") {
  wpi::math::Matrixd<2, 2> A{{1, 1}, {0, 1}};
  wpi::math::Matrixd<2, 1> B{{0}, {1}};
  wpi::math::Matrixd<2, 2> Q{{1, 0}, {0, 0}};
  wpi::math::Matrixd<1, 1> R{0.3};

  wpi::math::Matrixd<2, 2> Aref{{0.5, 1}, {0, 1}};
  Q = (A - Aref).transpose() * Q * (A - Aref);
  R = B.transpose() * Q * B + R;
  wpi::math::Matrixd<2, 1> N = (A - Aref).transpose() * Q * B;

  auto ret = wpi::math::DARE<2, 1>(A, B, Q, R, N);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, N, X);
}

TEST_CASE("DARETest FirstGeneralizedEigenvalueOfSTIsStable ABQR", "[wpimath]") {
  // The first generalized eigenvalue of (S, T) is stable

  wpi::math::Matrixd<2, 2> A{{0, 1}, {0, 0}};
  wpi::math::Matrixd<2, 1> B{{0}, {1}};
  wpi::math::Matrixd<2, 2> Q{{1, 0}, {0, 1}};
  wpi::math::Matrixd<1, 1> R{1};

  auto ret = wpi::math::DARE<2, 1>(A, B, Q, R);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, X);
}

TEST_CASE("DARETest FirstGeneralizedEigenvalueOfSTIsStable ABQRN",
          "[wpimath]") {
  // The first generalized eigenvalue of (S, T) is stable

  wpi::math::Matrixd<2, 2> A{{0, 1}, {0, 0}};
  wpi::math::Matrixd<2, 1> B{{0}, {1}};
  wpi::math::Matrixd<2, 2> Q{{1, 0}, {0, 1}};
  wpi::math::Matrixd<1, 1> R{1};

  wpi::math::Matrixd<2, 2> Aref{{0, 0.5}, {0, 0}};
  Q = (A - Aref).transpose() * Q * (A - Aref);
  R = B.transpose() * Q * B + R;
  wpi::math::Matrixd<2, 1> N = (A - Aref).transpose() * Q * B;

  auto ret = wpi::math::DARE<2, 1>(A, B, Q, R, N);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, N, X);
}

TEST_CASE("DARETest IdentitySystem ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, X);
}

TEST_CASE("DARETest IdentitySystem ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d N{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R, N);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, N, X);
}

TEST_CASE("DARETest MoreInputsThanStates ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const wpi::math::Matrixd<2, 3> B{{1.0, 0.0, 0.0}, {0.0, 0.5, 0.3}};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix3d R{Eigen::Matrix3d::Identity()};

  auto ret = wpi::math::DARE<2, 3>(A, B, Q, R);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, X);
}

TEST_CASE("DARETest MoreInputsThanStates ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const wpi::math::Matrixd<2, 3> B{{1.0, 0.0, 0.0}, {0.0, 0.5, 0.3}};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix3d R{Eigen::Matrix3d::Identity()};
  const wpi::math::Matrixd<2, 3> N{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};

  auto ret = wpi::math::DARE<2, 3>(A, B, Q, R, N);
  CHECK(ret);
  auto X = ret.value();

  ExpectMatrixEqual(X, X.transpose(), 1e-10);
  ExpectPositiveSemidefinite(X);
  ExpectDARESolution(A, B, Q, R, N, X);
}

TEST_CASE("DARETest IdenticalInputsShareEffort", "[wpimath]") {
  const Eigen::Matrix<double, 1, 1> A{1.0};
  const Eigen::Matrix<double, 1, 2> B{1.0, 1.0};
  const Eigen::Matrix<double, 1, 1> Q{1.0};

  // The inputs have the same effect and cost, so the optimal K uses them
  // equally
  for (double r : {1.0, 1e-6}) {
    CAPTURE(r);
    const Eigen::Matrix2d R = r * Eigen::Matrix2d::Identity();

    auto ret = wpi::math::DARE<1, 2>(A, B, Q, R);
    REQUIRE(ret);

    const auto& X = ret.value();
    const Eigen::Vector2d K =
        (B.transpose() * X * B + R).llt().solve(B.transpose() * X * A);
    CHECK_NEAR(K[0], K[1], 1e-6);
  }

  // BᵀXB is singular because the inputs are identical. This R is so small that
  // BᵀXB + R rounds to BᵀXB, so K can't be computed.
  const Eigen::Matrix2d R = 1e-16 * Eigen::Matrix2d::Identity();
  auto ret = wpi::math::DARE<1, 2>(A, B, Q, R);
  REQUIRE_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::DidNotConverge);
}

TEST_CASE("DARETest QNotSymmetric ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{{1.0, 1.0}, {0.0, 1.0}};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::QNotSymmetric);
}

TEST_CASE("DARETest QNotPositiveSemidefinite ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{-Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::QNotPositiveSemidefinite);
}

TEST_CASE("DARETest QNotSymmetric ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{{1.0, 1.0}, {0.0, 1.0}};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d N{2.0 * Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R, N);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::QNotSymmetric);
}

TEST_CASE("DARETest QNotPositiveSemidefinite ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d N{2.0 * Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R, N);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::QNotPositiveSemidefinite);
}

TEST_CASE("DARETest RNotSymmetric ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{{1.0, 1.0}, {0.0, 1.0}};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::RNotSymmetric);
}

TEST_CASE("DARETest RNotPositiveDefinite ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};

  const Eigen::Matrix2d R1{Eigen::Matrix2d::Zero()};
  auto ret1 = wpi::math::DARE<2, 2>(A, B, Q, R1);
  CHECK_FALSE(ret1);
  CHECK(ret1.error() == wpi::math::DAREError::RNotPositiveDefinite);

  const Eigen::Matrix2d R2{-Eigen::Matrix2d::Identity()};
  auto ret2 = wpi::math::DARE<2, 2>(A, B, Q, R2);
  CHECK_FALSE(ret2);
  CHECK(ret2.error() == wpi::math::DAREError::RNotPositiveDefinite);
}

TEST_CASE("DARETest RNotSymmetric ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d N{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{{1.0, 1.0}, {0.0, 1.0}};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R, N);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::RNotSymmetric);
}

TEST_CASE("DARETest RNotPositiveDefinite ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d N{Eigen::Matrix2d::Identity()};

  const Eigen::Matrix2d R1{Eigen::Matrix2d::Zero()};
  auto ret1 = wpi::math::DARE<2, 2>(A, B, Q, R1, N);
  CHECK_FALSE(ret1);
  CHECK(ret1.error() == wpi::math::DAREError::RNotPositiveDefinite);

  const Eigen::Matrix2d R2{-Eigen::Matrix2d::Identity()};
  auto ret2 = wpi::math::DARE<2, 2>(A, B, Q, R2, N);
  CHECK_FALSE(ret2);
  CHECK(ret2.error() == wpi::math::DAREError::RNotPositiveDefinite);
}

TEST_CASE("DARETest ABNotStabilizable ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Zero()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::ABNotStabilizable);
}

TEST_CASE("DARETest ABNotStabilizable ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Zero()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d N{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R, N);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::ABNotStabilizable);
}

TEST_CASE("DARETest ACNotDetectable ABQR", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Zero()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::ACNotDetectable);
}

TEST_CASE("DARETest ACNotDetectable ABQRN", "[wpimath]") {
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Zero()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d N{Eigen::Matrix2d::Zero()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R, N);
  CHECK_FALSE(ret);
  CHECK(ret.error() == wpi::math::DAREError::ACNotDetectable);
}

TEST_CASE("DARETest QDecomposition", "[wpimath]") {
  // Ensures the decomposition of Q into CᵀC is correct

  const Eigen::Matrix2d A{{1.0, 0.0}, {0.0, 0.0}};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};

  // (A, C₁) should be detectable pair
  const Eigen::Matrix2d C_1{{0.0, 0.0}, {1.0, 0.0}};
  const Eigen::Matrix2d Q_1 = C_1.transpose() * C_1;
  auto ret1 = wpi::math::DARE<2, 2>(A, B, Q_1, R);
  CHECK(ret1);

  // (A, C₂) shouldn't be detectable pair
  const Eigen::Matrix2d C_2 = C_1.transpose();
  const Eigen::Matrix2d Q_2 = C_2.transpose() * C_2;
  auto ret2 = wpi::math::DARE<2, 2>(A, B, Q_2, R);
  CHECK_FALSE(ret2);
}

TEST_CASE("DARETest DidNotConverge", "[wpimath]") {
  const Eigen::Matrix2d A{{1.0, 1.0}, {0.0, 1.0}};
  const Eigen::Matrix<double, 2, 1> B{0.0, 1.0};
  const Eigen::Matrix<double, 1, 1> R{1.0};

  // The solution overflows, but Q doesn't
  const Eigen::Matrix2d Q1 = 1e308 * Eigen::Matrix2d::Identity();

  auto ret1 = wpi::math::DARE<2, 1>(A, B, Q1, R);
  REQUIRE_FALSE(ret1);
  CHECK(ret1.error() == wpi::math::DAREError::DidNotConverge);

  // Skipping preconditions returns the approximate finite-horizon cost-to-go
  // instead
  auto ret2 = wpi::math::DARE<2, 1>(A, B, Q1, R, false);
  REQUIRE(ret2);
  CHECK(ret2.value().allFinite());

  // The approximate finite-horizon cost-to-go isn't finite
  const Eigen::Matrix2d Q2 =
      std::numeric_limits<double>::infinity() * Eigen::Matrix2d::Ones();

  auto ret3 = wpi::math::DARE<2, 1>(A, B, Q2, R, false);
  REQUIRE_FALSE(ret3);
  CHECK(ret3.error() == wpi::math::DAREError::DidNotConverge);
}

TEST_CASE("DARETest SolutionIsStabilizing", "[wpimath]") {
  // Rotating the states makes roundoff error comparable to a weak coupling
  const Eigen::Matrix2d T{{0.6, -0.8}, {0.8, 0.6}};
  const Eigen::Matrix<double, 2, 1> B = T * Eigen::Vector2d{0.0, 1.0};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix<double, 1, 1> R{1.0};

  // The unstable state is only controllable through the coupling. If it's too
  // weak for the solver, there should be an error instead of a bad solution.
  for (int exponent = 0; exponent <= 16; ++exponent) {
    const double coupling = std::pow(10.0, -exponent);
    CAPTURE(coupling);
    const Eigen::Matrix2d A =
        T * Eigen::Matrix2d{{1.2, coupling}, {0.0, 0.5}} * T.transpose();

    auto ret = wpi::math::DARE<2, 1>(A, B, Q, R);
    if (exponent <= 6) {
      REQUIRE(ret);
    }
    if (ret) {
      const auto& X = ret.value();
      const Eigen::Matrix<double, 1, 2> K =
          (B.transpose() * X * B + R).llt().solve(B.transpose() * X * A);
      const Eigen::Matrix2d A_cl = A - B * K;
      CHECK(A_cl.eigenvalues().cwiseAbs().maxCoeff() < 1.0);
    }
  }
}

TEST_CASE("DARETest UncontrollableSum", "[wpimath]") {
  // The states exchange material and the input only moves it between two of
  // them, so the marginally stable sum of the states is uncontrollable. No
  // stabilizing solution exists, even if roundoff error hides that from the
  // stabilizability check.
  const Eigen::MatrixXd Q = Eigen::MatrixXd::Identity(3, 3);
  const Eigen::MatrixXd R = Eigen::MatrixXd::Identity(1, 1);

  for (double input : {0.0, 1.0}) {
    const Eigen::MatrixXd B = Eigen::Vector3d{input, -input, 0.0};

    for (int i = 0; i < 64; ++i) {
      // Multiples of 1/16 make the columns of A sum to exactly one
      const double a = (1 + i % 4) / 16.0;
      const double b = (1 + i / 4 % 4) / 16.0;
      const double c = (1 + i / 16) / 16.0;
      const Eigen::MatrixXd A = Eigen::Matrix3d{
          {1.0 - a - b, a, b}, {a, 1.0 - a - c, c}, {b, c, 1.0 - b - c}};
      CAPTURE(input, a, b, c);

      CHECK_FALSE(
          (wpi::math::DARE<Eigen::Dynamic, Eigen::Dynamic>(A, B, Q, R)));
    }
  }
}

TEST_CASE("DARETest IterationLimit", "[wpimath]") {
  // Cost grows without bound since the states are uncontrollable, but is still
  // finite when the iteration limit is reached
  const Eigen::Matrix2d A{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d B{Eigen::Matrix2d::Zero()};
  const Eigen::Matrix2d Q{Eigen::Matrix2d::Identity()};
  const Eigen::Matrix2d R{Eigen::Matrix2d::Identity()};

  auto ret = wpi::math::DARE<2, 2>(A, B, Q, R, false);
  REQUIRE(ret);
  CHECK(ret.value().allFinite());
}
