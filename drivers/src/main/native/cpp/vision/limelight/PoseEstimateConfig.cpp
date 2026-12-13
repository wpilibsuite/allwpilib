// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/PoseEstimateConfig.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>

#include "detail/RejectionFlags.hpp"

namespace wpi::limelight {

PoseEstimateConfig& PoseEstimateConfig::WithMinTagCount(int minTagCount) {
  m_minTagCount = std::max(1, minTagCount);
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithMaxSingleTagAmbiguity(
    double maxSingleTagAmbiguity) {
  m_maxSingleTagAmbiguity = std::clamp(maxSingleTagAmbiguity, 0.0, 1.0);
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithMaxSingleTagDistance(
    wpi::units::meter_t maxSingleTagDistance) {
  m_maxSingleTagDistance = std::clamp(maxSingleTagDistance.value(), 0.0,
                                      std::numeric_limits<double>::max());
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithMaxAvgTagDistance(
    wpi::units::meter_t maxAvgTagDistance) {
  m_maxAvgTagDistance = std::clamp(maxAvgTagDistance.value(), 0.0,
                                   std::numeric_limits<double>::max());
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithMinAvgTagArea(
    double minAvgTagArea) {
  m_minAvgTagArea = std::clamp(minAvgTagArea, 0.0, 100.0);
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithFieldBounds(
    wpi::units::meter_t fieldLength, wpi::units::meter_t fieldWidth) {
  m_fieldLengthMeters =
      std::clamp(fieldLength.value(), 0.0, std::numeric_limits<double>::max());
  m_fieldWidthMeters =
      std::clamp(fieldWidth.value(), 0.0, std::numeric_limits<double>::max());
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithFieldBoundsMargin(
    wpi::units::meter_t margin) {
  m_fieldBoundsMarginMeters =
      std::clamp(margin.value(), -std::numeric_limits<double>::max(),
                 std::numeric_limits<double>::max());
  return *this;
}

PoseEstimateConfig PoseEstimateConfig::DefaultMT1() {
  PoseEstimateConfig config;
  config.WithMaxSingleTagAmbiguity(0.7)
      .WithMaxSingleTagDistance(wpi::units::meter_t{3.0})
      .WithStdDevXY(wpi::units::meter_t{0.5});
  return config;
}

PoseEstimateConfig PoseEstimateConfig::DefaultMT2() {
  PoseEstimateConfig config;
  config.WithStdDevXY(wpi::units::meter_t{0.3});
  return config;
}

PoseEstimateConfig PoseEstimateConfig::NoFiltering() {
  return NoFiltering(wpi::units::meter_t{0.5}, UNTRUSTED_THETA);
}

PoseEstimateConfig PoseEstimateConfig::NoFiltering(
    wpi::units::meter_t xyStdDev, wpi::units::radian_t thetaStdDev) {
  PoseEstimateConfig config;
  config.WithStdDevXY(xyStdDev)
      .WithStdDevTheta(thetaStdDev)
      .WithStdDevDistanceScaling(0)
      .WithStdDevTagCountDivision(0);
  return config;
}

PoseEstimateConfig& PoseEstimateConfig::WithStdDevXY(wpi::units::meter_t base) {
  m_xyStdDev = std::clamp(base.value(), kMinXYStdDev, UNTRUSTED_XY.value());
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithStdDevXY(wpi::units::meter_t base,
                                                     wpi::units::meter_t min,
                                                     wpi::units::meter_t max) {
  WithStdDevXY(base);
  double lo = std::clamp(min.value(), kMinXYStdDev, UNTRUSTED_XY.value());
  double hi = std::clamp(max.value(), kMinXYStdDev, UNTRUSTED_XY.value());
  m_minXYStdDev = std::min(lo, hi);
  m_maxXYStdDev = std::max(lo, hi);
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithStdDevTheta(
    wpi::units::radian_t base) {
  m_thetaStdDev = std::clamp(base.value(), MIN_THETA_STD_DEV.value(),
                             UNTRUSTED_THETA.value());
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithStdDevTheta(
    wpi::units::radian_t base, wpi::units::radian_t min,
    wpi::units::radian_t max) {
  WithStdDevTheta(base);
  double lo = std::clamp(min.value(), MIN_THETA_STD_DEV.value(),
                         UNTRUSTED_THETA.value());
  double hi = std::clamp(max.value(), MIN_THETA_STD_DEV.value(),
                         UNTRUSTED_THETA.value());
  m_minThetaStdDev = std::min(lo, hi);
  m_maxThetaStdDev = std::max(lo, hi);
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithStdDevDistanceScaling(
    double exponent) {
  m_distanceExponent = std::clamp(exponent, 0.0, 10.0);
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithStdDevDistanceScaling(
    double exponent, wpi::units::meter_t min, wpi::units::meter_t max) {
  WithStdDevDistanceScaling(exponent);
  double lo = std::clamp(min.value(), 0.0, std::numeric_limits<double>::max());
  double hi = std::clamp(max.value(), 0.0, std::numeric_limits<double>::max());
  m_minScalingDistance = std::min(lo, hi);
  m_maxScalingDistance = std::max(lo, hi);
  return *this;
}

PoseEstimateConfig& PoseEstimateConfig::WithStdDevTagCountDivision(
    double exponent) {
  m_tagCountExponent = std::clamp(exponent, 0.0, 10.0);
  return *this;
}

std::string PoseEstimateConfig::DescribeRejection(int flags) {
  if (flags == 0) {
    return "";
  }
  std::string out;
  for (size_t i = 0; i < detail::kRejectionFlags.size(); i++) {
    if ((flags & detail::kRejectionFlags[i]) != 0) {
      if (!out.empty()) {
        out.push_back('|');
      }
      out.append(detail::kRejectionNames[i]);
    }
  }
  return out;
}

}  // namespace wpi::limelight
