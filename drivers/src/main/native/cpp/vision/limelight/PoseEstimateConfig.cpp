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

PoseEstimateConfig PoseEstimateConfig::WithMinTagCount(int minTagCount) const {
  PoseEstimateConfig copy{*this};
  copy.m_minTagCount = std::max(1, minTagCount);
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithMaxSingleTagAmbiguity(
    double maxSingleTagAmbiguity) const {
  PoseEstimateConfig copy{*this};
  copy.m_maxSingleTagAmbiguity = std::clamp(maxSingleTagAmbiguity, 0.0, 1.0);
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithMaxSingleTagDistance(
    wpi::units::meter_t maxSingleTagDistance) const {
  PoseEstimateConfig copy{*this};
  copy.m_maxSingleTagDistance = std::clamp(maxSingleTagDistance.value(), 0.0,
                                           std::numeric_limits<double>::max());
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithMaxAvgTagDistance(
    wpi::units::meter_t maxAvgTagDistance) const {
  PoseEstimateConfig copy{*this};
  copy.m_maxAvgTagDistance = std::clamp(maxAvgTagDistance.value(), 0.0,
                                        std::numeric_limits<double>::max());
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithMinAvgTagArea(
    double minAvgTagArea) const {
  PoseEstimateConfig copy{*this};
  copy.m_minAvgTagArea = std::clamp(minAvgTagArea, 0.0, 100.0);
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithFieldBounds(
    wpi::units::meter_t fieldLength, wpi::units::meter_t fieldWidth) const {
  PoseEstimateConfig copy{*this};
  copy.m_fieldLengthMeters =
      std::clamp(fieldLength.value(), 0.0, std::numeric_limits<double>::max());
  copy.m_fieldWidthMeters =
      std::clamp(fieldWidth.value(), 0.0, std::numeric_limits<double>::max());
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithFieldBoundsMargin(
    wpi::units::meter_t margin) const {
  PoseEstimateConfig copy{*this};
  copy.m_fieldBoundsMarginMeters =
      std::clamp(margin.value(), -std::numeric_limits<double>::max(),
                 std::numeric_limits<double>::max());
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::DefaultMT1() {
  return PoseEstimateConfig{}
      .WithMaxSingleTagAmbiguity(0.7)
      .WithMaxSingleTagDistance(wpi::units::meter_t{3.0})
      .WithStdDevXY(wpi::units::meter_t{0.5});
}

PoseEstimateConfig PoseEstimateConfig::DefaultMT2() {
  return PoseEstimateConfig{}.WithStdDevXY(wpi::units::meter_t{0.3});
}

PoseEstimateConfig PoseEstimateConfig::NoFiltering() {
  return NoFiltering(wpi::units::meter_t{0.5}, UNTRUSTED_THETA);
}

PoseEstimateConfig PoseEstimateConfig::NoFiltering(
    wpi::units::meter_t xyStdDev, wpi::units::radian_t thetaStdDev) {
  return PoseEstimateConfig{}
      .WithStdDevXY(xyStdDev)
      .WithStdDevTheta(thetaStdDev)
      .WithStdDevDistanceScaling(0)
      .WithStdDevTagCountDivision(0);
}

PoseEstimateConfig PoseEstimateConfig::WithStdDevXY(
    wpi::units::meter_t base) const {
  PoseEstimateConfig copy{*this};
  copy.m_xyStdDev =
      std::clamp(base.value(), kMinXYStdDev, UNTRUSTED_XY.value());
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithStdDevXY(
    wpi::units::meter_t base, wpi::units::meter_t min,
    wpi::units::meter_t max) const {
  PoseEstimateConfig copy = WithStdDevXY(base);
  double lo = std::clamp(min.value(), kMinXYStdDev, UNTRUSTED_XY.value());
  double hi = std::clamp(max.value(), kMinXYStdDev, UNTRUSTED_XY.value());
  copy.m_minXYStdDev = std::min(lo, hi);
  copy.m_maxXYStdDev = std::max(lo, hi);
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithStdDevTheta(
    wpi::units::radian_t base) const {
  PoseEstimateConfig copy{*this};
  copy.m_thetaStdDev = std::clamp(base.value(), MIN_THETA_STD_DEV.value(),
                                  UNTRUSTED_THETA.value());
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithStdDevTheta(
    wpi::units::radian_t base, wpi::units::radian_t min,
    wpi::units::radian_t max) const {
  PoseEstimateConfig copy = WithStdDevTheta(base);
  double lo = std::clamp(min.value(), MIN_THETA_STD_DEV.value(),
                         UNTRUSTED_THETA.value());
  double hi = std::clamp(max.value(), MIN_THETA_STD_DEV.value(),
                         UNTRUSTED_THETA.value());
  copy.m_minThetaStdDev = std::min(lo, hi);
  copy.m_maxThetaStdDev = std::max(lo, hi);
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithStdDevDistanceScaling(
    double exponent) const {
  PoseEstimateConfig copy{*this};
  copy.m_distanceExponent = std::clamp(exponent, 0.0, 10.0);
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithStdDevDistanceScaling(
    double exponent, wpi::units::meter_t min, wpi::units::meter_t max) const {
  PoseEstimateConfig copy = WithStdDevDistanceScaling(exponent);
  double lo = std::clamp(min.value(), 0.0, std::numeric_limits<double>::max());
  double hi = std::clamp(max.value(), 0.0, std::numeric_limits<double>::max());
  copy.m_minScalingDistance = std::min(lo, hi);
  copy.m_maxScalingDistance = std::max(lo, hi);
  return copy;
}

PoseEstimateConfig PoseEstimateConfig::WithStdDevTagCountDivision(
    double exponent) const {
  PoseEstimateConfig copy{*this};
  copy.m_tagCountExponent = std::clamp(exponent, 0.0, 10.0);
  return copy;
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
