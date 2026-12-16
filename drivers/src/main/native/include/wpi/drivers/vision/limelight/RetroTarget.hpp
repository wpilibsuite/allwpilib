// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/drivers/vision/limelight/LimelightTarget.hpp"
#include "wpi/math/geometry/Pose3d.hpp"

namespace wpi::limelight {

/**
 * A color/retroreflective target.
 */
struct RetroTarget : public LimelightTarget {
  /** Camera pose in target space. */
  wpi::math::Pose3d cameraPoseTargetSpace;
  /** Target pose in camera space. */
  wpi::math::Pose3d targetPoseCameraSpace;
  /** Target pose in robot space. */
  wpi::math::Pose3d targetPoseRobotSpace;
  /** Robot pose in target space. */
  wpi::math::Pose3d robotPoseTargetSpace;
  /** Robot pose in field space. */
  wpi::math::Pose3d robotPoseFieldSpace;
};

}  // namespace wpi::limelight
