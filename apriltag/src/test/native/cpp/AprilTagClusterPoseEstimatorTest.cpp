// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/apriltag/AprilTagClusterPoseEstimator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <stdexcept>
#include <vector>

#include <Eigen/Core>
#include <catch2/catch_test_macros.hpp>

#include "wpi/math/geometry/Quaternion.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"

using namespace wpi::apriltag;

namespace {

const AprilTagPoseEstimator::Config kConfig{0.1651_m, 600.0, 600.0, 320.0,
                                            240.0};

// Transform from the camera to the tag poses' coordinate frame
const wpi::math::Transform3d kCameraToOrigin{
    wpi::math::Translation3d{0.1_m, -0.05_m, 3_m},
    wpi::math::Rotation3d{0.1_rad, -0.2_rad, 0.05_rad}};

std::array<double, 8> ProjectCorners(
    const wpi::math::Pose3d& tagPose,
    const AprilTagPoseEstimator::Config& config = kConfig,
    const wpi::math::Transform3d& cameraToOrigin = kCameraToOrigin) {
  auto h = config.tagSize / 2;
  const std::array<wpi::math::Translation3d, 4> offsets{
      wpi::math::Translation3d{0_m, -h, -h},
      wpi::math::Translation3d{0_m, h, -h},
      wpi::math::Translation3d{0_m, h, h},
      wpi::math::Translation3d{0_m, -h, h},
  };
  std::array<double, 8> corners;
  for (int i = 0; i < 4; ++i) {
    auto p = tagPose.Translation() + offsets[i].RotateBy(tagPose.Rotation());
    auto c =
        p.RotateBy(cameraToOrigin.Rotation()) + cameraToOrigin.Translation();
    corners[2 * i] = config.fx * c.X().value() / c.Z().value() + config.cx;
    corners[2 * i + 1] = config.fy * c.Y().value() / c.Z().value() + config.cy;
  }
  return corners;
}

void CheckNear(const wpi::math::Transform3d& expected,
               const wpi::math::Transform3d& actual,
               double translationTolerance = 1e-5,
               double angleTolerance = 1e-5) {
  CHECK(expected.Translation().Distance(actual.Translation()).value() <
        translationTolerance);
  // A rotation can come out as 2π instead of 0 depending on the quaternion's
  // sign, so measure the angle the short way round.
  double angle = std::abs(
      actual.Rotation().RelativeTo(expected.Rotation()).Angle().value());
  CHECK(std::min(angle, 2 * std::numbers::pi - angle) < angleTolerance);
}

}  // namespace

TEST_CASE("AprilTagClusterPoseEstimatorTest MultiTag", "[apriltag][cluster]") {
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{0_m, 0_m, 0_m,
                            wpi::math::Rotation3d{0_deg, 90_deg, 0_deg}}},
      {2, wpi::math::Pose3d{0.5_m, 0.2_m, 0.1_m,
                            wpi::math::Rotation3d{0_deg, 80_deg, 10_deg}}},
  };

  std::vector<int> ids{1, 2, 7};
  std::vector<std::array<double, 8>> corners{
      ProjectCorners(tagPoses[1]), ProjectCorners(tagPoses[2]),
      std::array<double, 8>{}};  // unknown tag, ignored

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CheckNear(kCameraToOrigin, estimate.pose1);
  CHECK(estimate.error1 < 1e-3);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest SingleTag", "[apriltag][cluster]") {
  std::map<int, wpi::math::Pose3d> tagPoses{
      {4, wpi::math::Pose3d{0.2_m, 0.1_m, 0_m,
                            wpi::math::Rotation3d{0_deg, 90_deg, 0_deg}}},
  };

  std::vector<int> ids{4};
  std::vector<std::array<double, 8>> corners{ProjectCorners(tagPoses[4])};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CheckNear(kCameraToOrigin, estimate.pose1);
  CHECK(estimate.error1 <= estimate.error2);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest SingleTagFarFromOrigin",
          "[apriltag][cluster]") {
  // A 20 cm upright tag far from the origin, yawed 90° so it faces +Y, with
  // the camera 2 m in front of it looking straight at it.
  const AprilTagPoseEstimator::Config config{0.2_m, 600.0, 600.0, 320.0, 240.0};
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{6.5_m, 1.1_m, 1.3_m,
                            wpi::math::Rotation3d{0_deg, 0_deg, 90_deg}}},
  };
  // The camera is at (6.5, 3.1, 1.3) facing -Y. Its axes (OpenCV convention:
  // X right, Y down, Z forward) are -X, -Z and -Y in field coordinates.
  Eigen::Matrix3d fieldToCamera;
  fieldToCamera << -1, 0, 0,  //
      0, 0, -1,               //
      0, -1, 0;
  const wpi::math::Transform3d cameraToOrigin{
      wpi::math::Translation3d{6.5_m, 1.3_m, 3.1_m},
      wpi::math::Rotation3d{fieldToCamera}};

  std::vector<int> ids{1};
  std::vector<std::array<double, 8>> corners{
      ProjectCorners(tagPoses[1], config, cameraToOrigin)};

  AprilTagClusterPoseEstimator estimator{config};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  // Looking exactly straight at a tag, small tilts barely move its corners, so
  // the solved pose varies by a few millimeters between platforms even though
  // it fits the corners almost exactly. The tolerances still catch a flipped
  // or wrong pose.
  CheckNear(cameraToOrigin, estimate.pose1, 0.01, 0.01);
  CHECK(estimate.error1 < 1e-3);
}

namespace {

// Returns the transform from a camera at cameraPose (field coordinates, X
// forward, Y left, Z up) to the field, with the camera in OpenCV axes.
wpi::math::Transform3d CameraToField(const wpi::math::Pose3d& cameraPose) {
  // OpenCV's X, Y and Z axes are the camera's -Y, -Z and X
  Eigen::Matrix3d cameraFromOpenCV;
  cameraFromOpenCV << 0, 0, 1,  //
      -1, 0, 0,                 //
      0, -1, 0;
  const wpi::math::Transform3d cameraToOpenCV{
      wpi::math::Translation3d{}, wpi::math::Rotation3d{cameraFromOpenCV}};
  const wpi::math::Transform3d fieldToCamera{cameraPose.Translation(),
                                             cameraPose.Rotation()};
  return cameraToOpenCV.Inverse() + fieldToCamera.Inverse();
}

// A 16.51 cm tag at the origin facing +X, seen from 5 m away at 20° off its
// normal.
const wpi::math::Pose3d kObliqueTagPose{};
const wpi::math::Transform3d kObliqueCameraToField = CameraToField(
    wpi::math::Pose3d{5_m * std::cos(20 * std::numbers::pi / 180),
                      5_m * std::sin(20 * std::numbers::pi / 180), 0_m,
                      wpi::math::Rotation3d{0_deg, 0_deg, 200_deg}});

}  // namespace

TEST_CASE("AprilTagClusterPoseEstimatorTest SingleTagReturnsBothPoses",
          "[apriltag][cluster]") {
  std::map<int, wpi::math::Pose3d> tagPoses{{3, kObliqueTagPose}};
  std::vector<int> ids{3};
  std::vector<std::array<double, 8>> corners{
      ProjectCorners(kObliqueTagPose, kConfig, kObliqueCameraToField)};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CheckNear(kObliqueCameraToField, estimate.pose1, 1e-4, 1e-4);
  CHECK(estimate.error1 < 1e-3);
  // A single tag has a second, reflected pose; it must be reported rather
  // than dropped so the ambiguity reflects it.
  CHECK(std::isfinite(estimate.error2));
  CHECK(estimate.error1 <= estimate.error2);
  // The two candidates place the camera in different positions
  CHECK(estimate.pose1.Inverse()
            .Translation()
            .Distance(estimate.pose2.Inverse().Translation())
            .value() > 0.1);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest SingleTagNoisyCornersAmbiguous",
          "[apriltag][cluster]") {
  // With subpixel corner noise on a small, distant tag, the true and
  // reflected poses fit the corners about equally well, so the estimate must
  // report a high ambiguity and keep the true pose as one of its candidates.
  std::map<int, wpi::math::Pose3d> tagPoses{{3, kObliqueTagPose}};
  auto noisy = ProjectCorners(kObliqueTagPose, kConfig, kObliqueCameraToField);
  const std::array<double, 8> noise{0.3, -0.2, -0.25, 0.15,
                                    0.2, 0.3,  -0.3,  -0.1};
  for (size_t i = 0; i < noisy.size(); ++i) {
    noisy[i] += noise[i];
  }
  std::vector<int> ids{3};
  std::vector<std::array<double, 8>> corners{noisy};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CHECK(std::isfinite(estimate.error2));
  CHECK(estimate.GetAmbiguity() > 0.2);
  // Compare camera positions in field coordinates. At 5 m, this much corner
  // noise moves the solved camera by a few tens of centimeters, while the
  // reflected pose lands about 3.4 m away, so 1 m tells the two apart.
  auto expected = kObliqueCameraToField.Inverse().Translation();
  double nearest = std::min(
      expected.Distance(estimate.pose1.Inverse().Translation()).value(),
      expected.Distance(estimate.pose2.Inverse().Translation()).value());
  CHECK(nearest < 1.0);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest CoplanarTagsReturnBothPoses",
          "[apriltag][cluster]") {
  // Two coplanar tags away from the origin, on a wall facing 30° off +X and
  // rolled differently, seen from 20° off the wall's normal.
  const wpi::math::Pose3d wallPose{6.5_m, 1.1_m, 1.3_m,
                                   wpi::math::Rotation3d{0_deg, 0_deg, 30_deg}};
  std::map<int, wpi::math::Pose3d> tagPoses;
  tagPoses[1] = wallPose + wpi::math::Transform3d{
                               wpi::math::Translation3d{0_m, -0.1_m, 0_m},
                               wpi::math::Rotation3d{}};
  tagPoses[2] = wallPose + wpi::math::Transform3d{
                               wpi::math::Translation3d{0_m, 0.1_m, 0.05_m},
                               wpi::math::Rotation3d{90_deg, 0_deg, 0_deg}};
  const auto cameraToField = CameraToField(
      wallPose + wpi::math::Transform3d{
                     wpi::math::Translation3d{
                         5_m * std::cos(20 * std::numbers::pi / 180),
                         5_m * std::sin(20 * std::numbers::pi / 180), 0_m},
                     wpi::math::Rotation3d{0_deg, 0_deg, 200_deg}});

  std::vector<int> ids{1, 2};
  std::vector<std::array<double, 8>> corners{
      ProjectCorners(tagPoses[1], kConfig, cameraToField),
      ProjectCorners(tagPoses[2], kConfig, cameraToField)};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CheckNear(cameraToField, estimate.pose1, 1e-4, 1e-4);
  CHECK(estimate.error1 < 1e-3);
  CHECK(std::isfinite(estimate.error2));
  CHECK(estimate.pose1.Inverse()
            .Translation()
            .Distance(estimate.pose2.Inverse().Translation())
            .value() > 0.1);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest CoplanarTagsNoisyCornersAmbiguous",
          "[apriltag][cluster]") {
  // Two coplanar tags 20 cm apart, seen from 5 m away at 20° off their normal
  // with less than 0.3 pixels of corner noise. SQPnP alone returns only the
  // reflected pose here, over 3 m from the true one.
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{0_m, -0.1_m, 0_m, wpi::math::Rotation3d{}}},
      {2, wpi::math::Pose3d{0_m, 0.1_m, 0_m, wpi::math::Rotation3d{}}}};
  std::vector<int> ids{1, 2};
  std::vector<std::array<double, 8>> corners{
      {299.578, 249.591, 318.126, 249.701, 318.094, 230.196, 299.447, 230.148},
      {322.224, 250.213, 340.628, 249.780, 340.660, 229.781, 322.193, 230.373}};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CHECK(std::isfinite(estimate.error2));
  CHECK(estimate.GetAmbiguity() > 0.2);
  CHECK(kObliqueCameraToField.Inverse()
            .Translation()
            .Distance(estimate.pose1.Inverse().Translation())
            .value() < 1.0);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest NearlyCoplanarTagsAmbiguous",
          "[apriltag][cluster]") {
  // Tags that are slightly out of plane with each other are as ambiguous as
  // coplanar ones, and the result must not depend on the order of the tags.
  // SQPnP alone returns only the reflected pose here, over 3 m from the true
  // one.
  const std::array<double, 8> corners1{299.378, 249.591, 318.126, 249.701,
                                       318.094, 230.196, 299.447, 230.148};
  const std::array<double, 8> corners2{322.224, 250.213, 340.628, 249.780,
                                       340.660, 229.781, 322.193, 230.373};
  const auto expected = kObliqueCameraToField.Inverse().Translation();

  AprilTagClusterPoseEstimator estimator{kConfig};
  for (auto yaw : {0_deg, 0.25_deg, 0.5_deg, 1_deg, 2_deg}) {
    CAPTURE(yaw.value());
    std::map<int, wpi::math::Pose3d> tagPoses{
        {1, wpi::math::Pose3d{0_m, -0.1_m, 0_m, wpi::math::Rotation3d{}}},
        {2, wpi::math::Pose3d{0_m, 0.1_m, 0_m,
                              wpi::math::Rotation3d{0_deg, 0_deg, yaw}}}};
    std::vector<int> ids{1, 2};
    std::vector<std::array<double, 8>> corners{corners1, corners2};
    auto estimate = estimator.Estimate(ids, corners, tagPoses);

    CHECK(std::isfinite(estimate.error2));
    CHECK(estimate.GetAmbiguity() > 0.2);
    // The noise decides which pose fits better, but one must be the true one
    CHECK(
        std::min(
            expected.Distance(estimate.pose1.Inverse().Translation()).value(),
            expected.Distance(estimate.pose2.Inverse().Translation()).value()) <
        1.0);

    std::vector<int> reversedIds{2, 1};
    std::vector<std::array<double, 8>> reversedCorners{corners2, corners1};
    auto reversed = estimator.Estimate(reversedIds, reversedCorners, tagPoses);
    CheckNear(estimate.pose1, reversed.pose1, 1e-3, 1e-3);
    CheckNear(estimate.pose2, reversed.pose2, 1e-3, 1e-3);
    CHECK(std::abs(estimate.GetAmbiguity() - reversed.GetAmbiguity()) < 1e-3);
  }
}

TEST_CASE("AprilTagClusterPoseEstimatorTest NoncoplanarTagsNotAmbiguous",
          "[apriltag][cluster]") {
  // Tags on two faces of a corner only fit one pose well
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{0_m, -0.1_m, 0_m,
                            wpi::math::Rotation3d{0_deg, 0_deg, -45_deg}}},
      {2, wpi::math::Pose3d{0_m, 0.1_m, 0_m,
                            wpi::math::Rotation3d{0_deg, 0_deg, 45_deg}}}};
  std::vector<int> ids{1, 2};
  std::vector<std::array<double, 8>> corners{
      ProjectCorners(tagPoses[1], kConfig, kObliqueCameraToField),
      ProjectCorners(tagPoses[2], kConfig, kObliqueCameraToField)};
  const std::array<double, 8> noise{0.2, -0.1, -0.2,  0.15,
                                    0.1, 0.2,  -0.15, -0.1};
  for (size_t i = 0; i < noise.size(); ++i) {
    corners[0][i] += noise[i];
    corners[1][i] -= noise[(i + 3) % noise.size()];
  }

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CHECK(kObliqueCameraToField.Inverse()
            .Translation()
            .Distance(estimate.pose1.Inverse().Translation())
            .value() < 0.5);
  // Infinite error2 gives an ambiguity of 0
  CHECK(estimate.GetAmbiguity() < 0.2);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest CoplanarTagsHeadOn",
          "[apriltag][cluster]") {
  // Looking exactly straight at the tags' plane is a degenerate case for IPPE
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{0_m, -0.1_m, 0_m, wpi::math::Rotation3d{}}},
      {2, wpi::math::Pose3d{0_m, 0.1_m, 0_m, wpi::math::Rotation3d{}}}};
  const auto cameraToField = CameraToField(wpi::math::Pose3d{
      2_m, 0_m, 0_m, wpi::math::Rotation3d{0_deg, 0_deg, 180_deg}});
  std::vector<int> ids{1, 2};
  std::vector<std::array<double, 8>> corners{
      ProjectCorners(tagPoses[1], kConfig, cameraToField),
      ProjectCorners(tagPoses[2], kConfig, cameraToField)};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CheckNear(cameraToField, estimate.pose1, 0.01, 0.01);
  CHECK(estimate.error1 < 1e-3);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest CoplanarTagsHeadOnNoisyAccurate",
          "[apriltag][cluster]") {
  // Two coplanar tags 1 m apart seen head-on from 2 m away. They're far enough
  // apart to fix the pose, so corner noise must neither move it much nor make
  // it look ambiguous.
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{0_m, -0.5_m, 0_m, wpi::math::Rotation3d{}}},
      {2, wpi::math::Pose3d{0_m, 0.5_m, 0_m, wpi::math::Rotation3d{}}}};
  const auto cameraToField = CameraToField(wpi::math::Pose3d{
      2_m, 0_m, 0_m, wpi::math::Rotation3d{0_deg, 0_deg, 180_deg}});
  std::vector<int> ids{1, 2};
  std::vector<std::array<double, 8>> corners{
      ProjectCorners(tagPoses[1], kConfig, cameraToField),
      ProjectCorners(tagPoses[2], kConfig, cameraToField)};
  const std::array<double, 8> noise{0.2, -0.1, -0.2,  0.15,
                                    0.1, 0.2,  -0.15, -0.1};
  for (size_t i = 0; i < noise.size(); ++i) {
    corners[0][i] += noise[i];
    corners[1][i] -= noise[(i + 3) % noise.size()];
  }

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CHECK(cameraToField.Inverse()
            .Translation()
            .Distance(estimate.pose1.Inverse().Translation())
            .value() < 0.08);
  CHECK(estimate.GetAmbiguity() < 0.2);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest NonFiniteSolveReturnsFailed",
          "[apriltag][cluster]") {
  // NaN image corners can't be solved, which must be reported as a failed
  // estimate.
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{0_m, 0_m, 0_m,
                            wpi::math::Rotation3d{0_deg, 90_deg, 0_deg}}}};
  std::array<double, 8> nanCorners;
  nanCorners.fill(std::numeric_limits<double>::quiet_NaN());
  std::vector<int> ids{1};
  std::vector<std::array<double, 8>> corners{nanCorners};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, tagPoses);

  CHECK(std::isinf(estimate.error1));
  CHECK(std::isinf(estimate.error2));
}

TEST_CASE("AprilTagClusterPoseEstimatorTest NonFiniteTagPoseReturnsFailed",
          "[apriltag][cluster]") {
  // The image corners are valid, so only the known tag pose can reveal that the
  // result isn't usable.
  constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  const wpi::math::Pose3d goodPose{0_m, -0.1_m, 0_m, wpi::math::Rotation3d{}};
  const wpi::math::Pose3d otherPose{0_m, 0.1_m, 0_m, wpi::math::Rotation3d{}};
  const std::vector<wpi::math::Pose3d> badPoses{
      {wpi::units::meter_t{kNaN}, 0_m, 0_m, wpi::math::Rotation3d{}},
      {0_m, 0_m, wpi::units::meter_t{kInf}, wpi::math::Rotation3d{}},
      {0_m, 0_m, 0_m,
       wpi::math::Rotation3d{wpi::math::Quaternion{kNaN, 0, 0, 0}}}};
  const auto goodCorners =
      ProjectCorners(goodPose, kConfig, kObliqueCameraToField);
  const auto otherCorners =
      ProjectCorners(otherPose, kConfig, kObliqueCameraToField);

  AprilTagClusterPoseEstimator estimator{kConfig};
  for (const auto& badPose : badPoses) {
    std::vector<int> ids{1};
    std::vector<std::array<double, 8>> corners{goodCorners};
    auto single = estimator.Estimate(ids, corners, {{1, badPose}});
    CHECK(std::isinf(single.error1));
    CHECK(std::isinf(single.error2));

    // Also with a second, valid tag, whichever of them comes first
    ids = {1, 2};
    corners = {goodCorners, otherCorners};
    auto badFirst =
        estimator.Estimate(ids, corners, {{1, badPose}, {2, otherPose}});
    CHECK(std::isinf(badFirst.error1));
    auto badLast =
        estimator.Estimate(ids, corners, {{1, goodPose}, {2, badPose}});
    CHECK(std::isinf(badLast.error1));
  }
}

TEST_CASE("AprilTagClusterPoseEstimatorTest NoKnownTags",
          "[apriltag][cluster]") {
  std::vector<int> ids{1};
  std::vector<std::array<double, 8>> corners{std::array<double, 8>{}};

  AprilTagClusterPoseEstimator estimator{kConfig};
  auto estimate = estimator.Estimate(ids, corners, {});

  CHECK(std::isinf(estimate.error1));
  CHECK(std::isinf(estimate.error2));
}

TEST_CASE("AprilTagClusterPoseEstimatorTest DegenerateSolveReturnsFailed",
          "[apriltag][cluster]") {
  // Coincident image corners make OpenCV's SQPnP reject the input
  std::map<int, wpi::math::Pose3d> tagPoses{
      {1, wpi::math::Pose3d{0_m, 0_m, 0_m,
                            wpi::math::Rotation3d{0_deg, 90_deg, 0_deg}}},
      {2, wpi::math::Pose3d{0.5_m, 0_m, 0_m,
                            wpi::math::Rotation3d{0_deg, 90_deg, 0_deg}}}};
  std::array<double, 8> point;
  point.fill(100);
  std::vector<int> ids{1, 2};
  std::vector<std::array<double, 8>> corners{point, point};

  AprilTagClusterPoseEstimator estimator{kConfig};
  AprilTagPoseEstimate estimate;
  REQUIRE_NOTHROW(estimate = estimator.Estimate(ids, corners, tagPoses));

  CHECK(std::isinf(estimate.error1));
  CHECK(std::isinf(estimate.error2));
}

TEST_CASE("AprilTagClusterPoseEstimatorTest NullDetection",
          "[apriltag][cluster]") {
  std::vector<const AprilTagDetection*> detections{nullptr};

  AprilTagClusterPoseEstimator estimator{kConfig};
  CHECK_THROWS_AS(estimator.Estimate(detections, {}), std::invalid_argument);
}

TEST_CASE("AprilTagClusterPoseEstimatorTest MismatchedLengths",
          "[apriltag][cluster]") {
  std::vector<int> ids{1, 2};
  std::vector<std::array<double, 8>> corners{std::array<double, 8>{}};

  AprilTagClusterPoseEstimator estimator{kConfig};
  CHECK_THROWS_AS(estimator.Estimate(ids, corners, {}), std::invalid_argument);
}
