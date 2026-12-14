// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <limits>
#include <string>

#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/array.hpp"

namespace wpi::limelight {

class Limelight;

class PoseEstimate;

/**
 * Immutable rejection filter and standard-deviation scaling configuration for
 * pose estimates. Start from DefaultMT1(), DefaultMT2(), or NoFiltering(),
 * chain With* methods (each returns a modified copy), and attach via
 * Limelight::WithPoseEstimateConfigMT1() or WithPoseEstimateConfigMT2().
 */
class WPILIB_DLLEXPORT PoseEstimateConfig {
 public:
  /** Rejection flag: too few contributing tags. */
  static constexpr int REJECT_TAG_COUNT = 1 << 0;
  /** Rejection flag: single-tag ambiguity above maximum. */
  static constexpr int REJECT_AMBIGUITY = 1 << 1;
  /** Rejection flag: tag distance above maximum. */
  static constexpr int REJECT_TAG_DISTANCE = 1 << 2;
  /** Rejection flag: average tag area below minimum. */
  static constexpr int REJECT_TAG_AREA = 1 << 3;
  /** Rejection flag: pose outside configured field bounds. */
  static constexpr int REJECT_FIELD_BOUNDS = 1 << 4;
  /** Rejection flag: source envelope had a decode error. */
  static constexpr int REJECT_DECODE_ERROR = 1 << 5;
  /** Rejection flag: value needed for fusion was NaN or infinite. */
  static constexpr int REJECT_NONFINITE = 1 << 6;
  /** Rejection flag: no usable capture timestamp. */
  static constexpr int REJECT_NO_TIMESTAMP = 1 << 7;
  /** Rejection flag: pose array absent, too short, or all-zero. */
  static constexpr int REJECT_MISSING_POSE = 1 << 8;
  /** Rejection flag: reported tag distance was zero or negative. */
  static constexpr int REJECT_BAD_METADATA = 1 << 9;
  /** Rejection flag: fiducials visible but none contributed to pose. */
  static constexpr int REJECT_NO_FIELDED_TAGS = 1 << 10;
  /** Rejection flag: live frame is older than the camera stale threshold. */
  static constexpr int REJECT_STALE = 1 << 11;

  /** Standard deviation large enough to exclude XY from fusion. */
  static constexpr wpi::units::meter_t UNTRUSTED_XY{9999999};
  /** Standard deviation large enough to exclude heading from fusion. */
  static constexpr wpi::units::radian_t UNTRUSTED_THETA{9999999};
  /** Minimum heading standard deviation. */
  static constexpr wpi::units::radian_t MIN_THETA_STD_DEV{0.01};

  /** Requires at least this many fielded contributing tags (minimum 1). */
  [[nodiscard]]
  PoseEstimateConfig WithMinTagCount(int minTagCount) const;

  /** Rejects single-tag estimates above this ambiguity (0-1; 1 disables). */
  [[nodiscard]]
  PoseEstimateConfig WithMaxSingleTagAmbiguity(
      double maxSingleTagAmbiguity) const;

  /** Rejects single-tag estimates beyond this distance (0 disables). */
  [[nodiscard]]
  PoseEstimateConfig WithMaxSingleTagDistance(
      wpi::units::meter_t maxSingleTagDistance) const;

  /** Rejects estimates with average tag distance above this limit (0 disables).
   */
  [[nodiscard]]
  PoseEstimateConfig WithMaxAvgTagDistance(
      wpi::units::meter_t maxAvgTagDistance) const;

  /** Rejects estimates with average tag area (%) below this limit (0 disables).
   */
  [[nodiscard]]
  PoseEstimateConfig WithMinAvgTagArea(double minAvgTagArea) const;

  /** Rejects estimates outside [0, fieldLength] x [0, fieldWidth] (0 disables).
   */
  [[nodiscard]]
  PoseEstimateConfig WithFieldBounds(wpi::units::meter_t fieldLength,
                                     wpi::units::meter_t fieldWidth) const;

  /** Sets margin outside field bounds (default 0.5 m; negative insets). */
  [[nodiscard]]
  PoseEstimateConfig WithFieldBoundsMargin(wpi::units::meter_t margin) const;

  /** Default MegaTag1 configuration (0.7 ambiguity, 3 m single-tag, untrusted
   * heading). */
  [[nodiscard]]
  static PoseEstimateConfig DefaultMT1();

  /** Default MegaTag2 configuration (no acceptance gates, untrusted heading).
   */
  [[nodiscard]]
  static PoseEstimateConfig DefaultMT2();

  /** Accepts all structurally valid estimates with fixed 0.5 m XY and untrusted
   * heading. */
  [[nodiscard]]
  static PoseEstimateConfig NoFiltering();

  /** Accepts all structurally valid estimates with fixed standard deviations.
   */
  [[nodiscard]]
  static PoseEstimateConfig NoFiltering(wpi::units::meter_t xyStdDev,
                                        wpi::units::radian_t thetaStdDev);

  /** Sets base XY standard deviation. */
  [[nodiscard]]
  PoseEstimateConfig WithStdDevXY(wpi::units::meter_t base) const;

  /** Sets base XY standard deviation clamped to [min, max]. */
  [[nodiscard]]
  PoseEstimateConfig WithStdDevXY(wpi::units::meter_t base,
                                  wpi::units::meter_t min,
                                  wpi::units::meter_t max) const;

  /** Sets base heading standard deviation (minimum MIN_THETA_STD_DEV). */
  [[nodiscard]]
  PoseEstimateConfig WithStdDevTheta(wpi::units::radian_t base) const;

  /** Sets base heading standard deviation clamped to [min, max]. */
  [[nodiscard]]
  PoseEstimateConfig WithStdDevTheta(wpi::units::radian_t base,
                                     wpi::units::radian_t min,
                                     wpi::units::radian_t max) const;

  /** Scales standard deviations by avgTagDistance^exponent (0 disables). */
  [[nodiscard]]
  PoseEstimateConfig WithStdDevDistanceScaling(double exponent) const;

  /** Scales standard deviations by clamped avgTagDistance^exponent. */
  [[nodiscard]]
  PoseEstimateConfig WithStdDevDistanceScaling(double exponent,
                                               wpi::units::meter_t min,
                                               wpi::units::meter_t max) const;

  /** Divides standard deviations by fieldedTagCount^exponent (default 0.5). */
  [[nodiscard]]
  PoseEstimateConfig WithStdDevTagCountDivision(double exponent) const;

  /** Formats rejection flags as pipe-separated names, or empty if accepted. */
  static std::string DescribeRejection(int flags);

 private:
  friend class wpi::limelight::Limelight;

  void ApplyTo(PoseEstimate& estimate) const;
  int Evaluate(const PoseEstimate& estimate) const;
  wpi::util::array<double, 3> Compute(const PoseEstimate& estimate) const;

  static constexpr double kMinXYStdDev = 0.0001;

  int m_minTagCount = 1;
  double m_maxSingleTagAmbiguity = 1.0;
  double m_maxSingleTagDistance = 0;
  double m_maxAvgTagDistance = 0;
  double m_minAvgTagArea = 0;
  double m_fieldLengthMeters = 0;
  double m_fieldWidthMeters = 0;
  double m_fieldBoundsMarginMeters = 0.5;

  double m_xyStdDev = 0.3;
  double m_thetaStdDev = UNTRUSTED_THETA.value();
  double m_distanceExponent = 1.0;
  double m_minScalingDistance = 0;
  double m_maxScalingDistance = std::numeric_limits<double>::max();
  double m_tagCountExponent = 0.5;
  double m_minXYStdDev = kMinXYStdDev;
  double m_maxXYStdDev = UNTRUSTED_XY.value();
  double m_minThetaStdDev = MIN_THETA_STD_DEV.value();
  double m_maxThetaStdDev = UNTRUSTED_THETA.value();
};

}  // namespace wpi::limelight
