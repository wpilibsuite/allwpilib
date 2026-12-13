// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cmath>
#include <span>
#include <string>
#include <vector>

#include "wpi/drivers/vision/limelight/Geometry.hpp"
#include "wpi/drivers/vision/limelight/LimelightTarget.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"
namespace wpi::limelight {

namespace detail {
struct Decoder;
}  // namespace detail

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

  /** Corner noise in pixels, or -1 if unavailable. */
  double cornerNoisePixels = -1;
  /** Number of frames behind cornerNoisePixels. */
  int cornerNoiseFrameCount = 0;
  /** Tilt uncertainty, or -1 degrees if unavailable. */
  wpi::units::degree_t tiltSigma{-1.0};

  /** @return 3D distance from the camera to this tag in meters */
  wpi::units::meter_t GetDistanceToCamera() const {
    return wpi::units::meter_t{Distance3d(targetPoseCameraSpace)};
  }

  /** @return 3D distance from the robot center to this tag in meters */
  wpi::units::meter_t GetDistanceToRobot() const {
    return wpi::units::meter_t{Distance3d(targetPoseRobotSpace)};
  }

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

  /** @return MegaTag1 robot pose in field space from this tag only, as a Pose3d
   */
  wpi::math::Pose3d GetRobotPoseFieldSpace() const {
    return ToPose3d(robotPoseFieldSpace);
  }

  /** @return MegaTag2 robot pose in field space from this tag only, as a Pose3d
   */
  wpi::math::Pose3d GetRobotPoseFieldSpaceMT2() const {
    return ToPose3d(robotPoseFieldSpaceMT2);
  }

 private:
  friend struct detail::Decoder;
  std::array<double, kPoseArrayLength> cameraPoseTargetSpace{};
  std::array<double, kPoseArrayLength> targetPoseCameraSpace{};
  std::array<double, kPoseArrayLength> targetPoseRobotSpace{};
  std::array<double, kPoseArrayLength> robotPoseTargetSpace{};
  std::array<double, kPoseArrayLength> robotPoseFieldSpace{};
  std::array<double, kPoseArrayLength> robotPoseFieldSpaceMT2{};

  static double Distance3d(std::span<const double> pose) {
    if (pose.size() < 3) {
      return 0;
    }
    return std::sqrt(pose[0] * pose[0] + pose[1] * pose[1] + pose[2] * pose[2]);
  }
};

}  // namespace wpi::limelight
