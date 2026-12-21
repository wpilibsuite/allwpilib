// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string>
#include <vector>

#include "wpi/drivers/vision/limelight/LimelightTarget.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"

namespace wpi::limelight {

/**
 * An AprilTag/fiducial target.
 */
struct FiducialTarget : public LimelightTarget {
  /** Fiducial/AprilTag ID */
  int fiducialId = 0;
  /** Fiducial family (e.g. "36h11") */
  std::string family;
  /** Target skew values */
  std::vector<double> skew;
  /** Pose ambiguity (lower is better). */
  double ambiguity = 0;
  /** True if this tag contributed to pose estimation. */
  bool fielded = false;

  /** Camera pose in target space. */
  wpi::math::Pose3d cameraPoseTargetSpace;
  /** Target pose in camera space. */
  wpi::math::Pose3d targetPoseCameraSpace;
  /** Target pose in robot space. */
  wpi::math::Pose3d targetPoseRobotSpace;
  /** Robot pose in target space. */
  wpi::math::Pose3d robotPoseTargetSpace;
  /** MegaTag1 robot pose in field space from this tag only. */
  wpi::math::Pose3d robotPoseFieldSpace;
  /** MegaTag2 robot pose in field space from this tag only. */
  wpi::math::Pose3d robotPoseFieldSpaceMT2;

  /** Corner noise in pixels, or -1 if unavailable. */
  double cornerNoisePixels = -1;
  /** Number of frames behind cornerNoisePixels. */
  int cornerNoiseFrameCount = 0;
  /** Tilt uncertainty, or -1 degrees if unavailable. */
  wpi::units::degree_t tiltSigma{-1.0};

  /** @return 3D distance from the camera to this tag in meters */
  wpi::units::meter_t GetDistanceToCamera() const {
    return targetPoseCameraSpace.Translation().Norm();
  }

  /** @return 3D distance from the robot center to this tag in meters */
  wpi::units::meter_t GetDistanceToRobot() const {
    return targetPoseRobotSpace.Translation().Norm();
  }
};

}  // namespace wpi::limelight
