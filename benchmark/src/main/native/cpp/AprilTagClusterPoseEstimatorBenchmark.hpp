// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cmath>
#include <map>
#include <vector>

#include <benchmark/benchmark.h>

#include "wpi/apriltag/AprilTagClusterPoseEstimator.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"

// Arguments are the number of tags the camera sees, all with known poses, and
// whether the tag pose map holds a whole field's tags instead of only the
// visible ones. The inputs match AprilTagClusterPoseEstimatorBenchmark.java, so
// the difference between the two is what the Java side and JNI cost.
inline void BM_AprilTagClusterPoseEstimate(benchmark::State& state) {
  const int visibleTags = static_cast<int>(state.range(0));
  const bool wholeField = state.range(1) != 0;

  // Same camera as AprilTagClusterPoseEstimatorTest
  const wpi::apriltag::AprilTagPoseEstimator::Config config{
      0.1651_m, 600.0, 600.0, 320.0, 240.0};
  const wpi::math::Transform3d cameraToOrigin{
      wpi::math::Translation3d{0.1_m, -0.05_m, 3_m},
      wpi::math::Rotation3d{0.1_rad, -0.2_rad, 0.05_rad}};

  // Number of tags on a 2026 FRC field
  constexpr int fieldTags = 32;

  // Visible tag positions on a wall 3 m in front of the camera, innermost first
  constexpr std::array<std::array<double, 2>, 8> visibleTagPositions{{
      {-0.15, -0.15},
      {0.15, -0.15},
      {-0.15, 0.15},
      {0.15, 0.15},
      {-0.45, -0.15},
      {0.45, -0.15},
      {-0.45, 0.15},
      {0.45, 0.15},
  }};

  // Rotation that turns a tag to face the camera
  const wpi::math::Rotation3d facingCamera{0_deg, 90_deg, 0_deg};

  // Projects a tag's corners into the camera the way
  // AprilTagClusterPoseEstimatorTest does, then moves them by up to a quarter
  // pixel so the solve doesn't see exact corners. The Java benchmark uses the
  // same values.
  auto projectCorners = [&](const wpi::math::Pose3d& tagPose, int tag) {
    auto noise = [](int k) { return 0.25 * std::sin(1.7 * k + 0.3); };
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
      int k = 8 * tag + 2 * i;
      corners[2 * i] =
          config.fx * c.X().value() / c.Z().value() + config.cx + noise(k);
      corners[2 * i + 1] =
          config.fy * c.Y().value() / c.Z().value() + config.cy + noise(k + 1);
    }
    return corners;
  };

  std::vector<int> ids;
  std::vector<std::array<double, 8>> corners;
  std::map<int, wpi::math::Pose3d> tagPoses;
  for (int i = 0; i < visibleTags; ++i) {
    wpi::math::Pose3d pose{wpi::units::meter_t{visibleTagPositions[i][0]},
                           wpi::units::meter_t{visibleTagPositions[i][1]}, 0_m,
                           facingCamera};
    ids.push_back(i + 1);
    corners.push_back(projectCorners(pose, i));
    tagPoses.emplace(i + 1, pose);
  }
  if (wholeField) {
    // The rest of the field's tags, out of view
    for (int id = visibleTags + 1; id <= fieldTags; ++id) {
      tagPoses.emplace(
          id,
          wpi::math::Pose3d{wpi::units::meter_t{0.5 * id}, 6_m, 1_m,
                            wpi::math::Rotation3d{
                                0_rad, 0_rad, wpi::units::radian_t{0.1 * id}}});
    }
  }

  wpi::apriltag::AprilTagClusterPoseEstimator estimator{config};

  // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
  for (auto _ : state) {
    auto estimate = estimator.Estimate(ids, corners, tagPoses);
    benchmark::DoNotOptimize(estimate);
  }
}
