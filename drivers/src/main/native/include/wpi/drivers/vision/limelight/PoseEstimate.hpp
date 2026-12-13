// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "wpi/drivers/vision/limelight/FiducialTarget.hpp"
#include "wpi/drivers/vision/limelight/Geometry.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateConfig.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateType.hpp"
#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/array.hpp"

namespace wpi::limelight {

/**
 * A robot pose estimate with the metadata needed for pose-estimator fusion.
 */
class WPILIB_DLLEXPORT PoseEstimate {
 public:
  wpi::math::Pose2d pose;
  /**
   * Latency-compensated capture timestamp in the local NetworkTables timebase.
   * Pass this value directly to AddVisionMeasurement in WPILib.
   */
  wpi::units::second_t timestamp{0.0};
  /** Total latency (capture + targeting) in milliseconds */
  wpi::units::millisecond_t latency{0.0};
  /** Camera-reported botpose tag count, telemetry only */
  int reportedTagCount = 0;
  /** Number of fielded tags. Used for validity, filtering, and standard
   *  deviation scaling */
  int fieldedTagCount = 0;
  /** Max distance between contributing tags in meters */
  wpi::units::meter_t tagSpan{0.0};
  /** Average distance to contributing tags in meters */
  wpi::units::meter_t avgTagDistance{0.0};
  /** Average area of contributing tags (percentage of image) */
  double avgTagAreaPercent = 0;
  /** Fusion-ready standard deviations [x meters, y meters, theta radians]. */
  wpi::util::array<double, 3> stdDevs{
      PoseEstimateConfig::UNTRUSTED_XY.value(),
      PoseEstimateConfig::UNTRUSTED_XY.value(),
      PoseEstimateConfig::UNTRUSTED_THETA.value()};
  /** Camera-reported standard deviations [x, y, z, roll, pitch, yaw]
   *  (telemetry only). */
  std::array<double, kPoseArrayLength> reportedStdDevs{};
  /** Visible fiducials in this frame. */
  std::vector<FiducialTarget> rawFiducials;
  /** Estimate algorithm and field origin. */
  PoseEstimateType type = PoseEstimateType::MT1_WPIBLUE;
  /** Frame index reported by the camera. */
  int64_t frameIndex = -1;
  /** OR of PoseEstimateConfig::REJECT_* flags (0 = accepted). */
  int rejectionFlags = 0;

  /**
   * @return The visible fiducials that contributed to pose estimation. These
   *         have FiducialTarget::fielded set
   */
  std::vector<FiducialTarget> GetFieldedFiducials() const;

  /** @return True if this estimate was produced by the MegaTag2 algorithm */
  bool IsMT2() const {
    return type == PoseEstimateType::MT2_WPIBLUE ||
           type == PoseEstimateType::MT2_WPIRED ||
           type == PoseEstimateType::MT2_CENTERED;
  }

  /** @return True if at least one fielded tag produced this estimate and no
   *          check rejected it. */
  bool IsValid() const { return fieldedTagCount > 0 && rejectionFlags == 0; }

  std::string ToString() const;
};

}  // namespace wpi::limelight
