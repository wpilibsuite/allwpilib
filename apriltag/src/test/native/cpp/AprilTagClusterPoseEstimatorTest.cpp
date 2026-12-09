// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/apriltag/AprilTagClusterPoseEstimator.hpp"

#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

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

std::array<double, 8> ProjectCorners(const wpi::math::Pose3d& tagPose) {
  auto h = kConfig.tagSize / 2;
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
        p.RotateBy(kCameraToOrigin.Rotation()) + kCameraToOrigin.Translation();
    corners[2 * i] = kConfig.fx * c.X().value() / c.Z().value() + kConfig.cx;
    corners[2 * i + 1] =
        kConfig.fy * c.Y().value() / c.Z().value() + kConfig.cy;
  }
  return corners;
}

void CheckNear(const wpi::math::Transform3d& expected,
               const wpi::math::Transform3d& actual) {
  CHECK(expected.Translation().Distance(actual.Translation()).value() < 1e-5);
  CHECK(std::abs(
            actual.Rotation().RelativeTo(expected.Rotation()).Angle().value()) <
        1e-5);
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
