// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <map>
#include <span>

#include "wpi/apriltag/AprilTagPoseEstimate.hpp"
#include "wpi/apriltag/AprilTagPoseEstimator.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::apriltag {

class AprilTagDetection;

/**
 * Pose estimator for clusters of AprilTag tags with known relative poses.
 *
 * The corners of every detected tag with a known pose are combined into a
 * single PnP solve, which is more accurate than estimating each tag's pose
 * individually.
 *
 * This class is provided by the AprilTag VendorDep
 */
class WPILIB_DLLEXPORT AprilTagClusterPoseEstimator
    : public AprilTagPoseEstimator {
 public:
  /**
   * Creates estimator.
   *
   * @param config Configuration
   */
  explicit AprilTagClusterPoseEstimator(
      const AprilTagPoseEstimator::Config& config)
      : AprilTagPoseEstimator{config} {}

  using AprilTagPoseEstimator::Estimate;

  /**
   * Estimates the pose of the tag poses' coordinate frame relative to the
   * camera. This returns one or two possible poses, along with the
   * reprojection error of each.
   *
   * Detections whose IDs are not in tagPoses are ignored. When the remaining
   * tags lie in or near one plane (including when there is only one), two
   * different poses can fit their corners about equally well. Both are
   * returned, so check the estimate's ambiguity before relying on the first.
   * The second pose is omitted if only one was found.
   *
   * @param detections Tag detections
   * @param tagPoses Map of tag IDs to tag poses
   * @return Initial and (possibly) second pose estimates, or an estimate with
   *     infinite error if no detections have a known pose or the solve fails
   * @throws std::invalid_argument if detections contains a null pointer
   */
  AprilTagPoseEstimate Estimate(
      std::span<const AprilTagDetection* const> detections,
      const std::map<int, wpi::math::Pose3d>& tagPoses) const;

  /**
   * Estimates the pose of the tag poses' coordinate frame relative to the
   * camera. This returns one or two possible poses, along with the
   * reprojection error of each.
   *
   * Tags whose IDs are not in tagPoses are ignored. When the remaining tags lie
   * in or near one plane (including when there is only one), two different
   * poses can fit their corners about equally well. Both are returned, so check
   * the estimate's ambiguity before relying on the first. The second pose is
   * omitted if only one was found.
   *
   * @param ids Tag IDs
   * @param corners Corner point arrays for each tag (X and Y for each corner in
   *     order)
   * @param tagPoses Map of tag IDs to tag poses
   * @return Initial and (possibly) second pose estimates, or an estimate with
   *     infinite error if no tags have a known pose or the solve fails
   * @throws std::invalid_argument if ids and corners are not the same length
   */
  AprilTagPoseEstimate Estimate(
      std::span<const int> ids, std::span<const std::array<double, 8>> corners,
      const std::map<int, wpi::math::Pose3d>& tagPoses) const;
};

}  // namespace wpi::apriltag
