// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>

#include "wpi/drivers/vision/limelight/Geometry.hpp"
#include "wpi/drivers/vision/limelight/LimelightTarget.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
namespace wpi::limelight {

namespace detail {
struct Decoder;
}  // namespace detail

/**
 * A color/retroreflective target.
 */
struct RetroTarget : public LimelightTarget {
  /** @return Camera pose in target space as a Pose3d */
  wpi::math::Pose3d GetCameraPoseTargetSpace() const {
    return ToPose3d(cameraPoseTargetSpace);
  }

  /** @return Target pose in camera space as a Pose3d */
  wpi::math::Pose3d GetTargetPoseCameraSpace() const {
    return ToPose3d(targetPoseCameraSpace);
  }

  /** @return Target pose in robot space as a Pose3d */
  wpi::math::Pose3d GetTargetPoseRobotSpace() const {
    return ToPose3d(targetPoseRobotSpace);
  }

  /** @return Robot pose in target space as a Pose3d */
  wpi::math::Pose3d GetRobotPoseTargetSpace() const {
    return ToPose3d(robotPoseTargetSpace);
  }

  /** @return Robot pose in field space as a Pose3d */
  wpi::math::Pose3d GetRobotPoseFieldSpace() const {
    return ToPose3d(robotPoseFieldSpace);
  }

 private:
  friend struct detail::Decoder;
  std::array<double, kPoseArrayLength> cameraPoseTargetSpace{};
  std::array<double, kPoseArrayLength> targetPoseCameraSpace{};
  std::array<double, kPoseArrayLength> targetPoseRobotSpace{};
  std::array<double, kPoseArrayLength> robotPoseTargetSpace{};
  std::array<double, kPoseArrayLength> robotPoseFieldSpace{};
};

}  // namespace wpi::limelight
