// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/PoseEstimate.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "detail/PoseEstimateTypeUtil.hpp"

namespace wpi::limelight {

std::vector<FiducialTarget> PoseEstimate::GetFieldedFiducials() const {
  std::vector<FiducialTarget> out;
  for (const FiducialTarget& fiducial : rawFiducials) {
    if (fiducial.fielded) {
      out.push_back(fiducial);
    }
  }
  return out;
}

std::string PoseEstimate::ToString() const {
  std::string rejection =
      rejectionFlags != 0
          ? " REJECTED:" + PoseEstimateConfig::DescribeRejection(rejectionFlags)
          : std::string{};
  return std::format(
      "PoseEstimate({} x={:.2f} y={:.2f} deg={:.1f} fieldedTags={} "
      "reportedTags={} avgDist={:.2f} ts={:.3f}{})",
      detail::PoseEstimateTypeName(type), pose.X().value(), pose.Y().value(),
      pose.Rotation().Degrees().value(), fieldedTagCount, reportedTagCount,
      avgTagDistance.value(), timestamp.value(), rejection);
}

void PoseEstimateConfig::ApplyTo(PoseEstimate& estimate) const {
  estimate.stdDevs = Compute(estimate);
  estimate.rejectionFlags |= Evaluate(estimate);
}

int PoseEstimateConfig::Evaluate(const PoseEstimate& estimate) const {
  int flags = 0;
  double maxFieldedAmbiguity = 0;
  bool nonfiniteAmbiguity = false;
  for (const FiducialTarget& fiducial : estimate.rawFiducials) {
    if (fiducial.fielded) {
      if (!std::isfinite(fiducial.ambiguity)) {
        nonfiniteAmbiguity = true;
      } else {
        maxFieldedAmbiguity = std::max(maxFieldedAmbiguity, fiducial.ambiguity);
      }
    }
  }
  int contributingTags = estimate.fieldedTagCount;

  if (contributingTags < m_minTagCount) {
    flags |= REJECT_TAG_COUNT;
  }
  if (m_maxSingleTagAmbiguity < 1.0 && contributingTags == 1) {
    if (nonfiniteAmbiguity || maxFieldedAmbiguity > m_maxSingleTagAmbiguity) {
      flags |= REJECT_AMBIGUITY;
    }
  }
  if (m_maxSingleTagDistance > 0 && contributingTags == 1 &&
      estimate.avgTagDistance.value() > m_maxSingleTagDistance) {
    flags |= REJECT_TAG_DISTANCE;
  }
  if (m_maxAvgTagDistance > 0 &&
      estimate.avgTagDistance.value() > m_maxAvgTagDistance) {
    flags |= REJECT_TAG_DISTANCE;
  }
  if (m_minAvgTagArea > 0 && (!std::isfinite(estimate.avgTagAreaPercent) ||
                              estimate.avgTagAreaPercent < m_minAvgTagArea)) {
    flags |= REJECT_TAG_AREA;
  }
  if (m_fieldLengthMeters > 0 && m_fieldWidthMeters > 0) {
    double x = estimate.pose.X().value();
    double y = estimate.pose.Y().value();
    bool centered = estimate.type == PoseEstimateType::MT1_CENTERED ||
                    estimate.type == PoseEstimateType::MT2_CENTERED;
    double xMin = centered ? -m_fieldLengthMeters / 2.0 : 0.0;
    double xMax = centered ? m_fieldLengthMeters / 2.0 : m_fieldLengthMeters;
    double yMin = centered ? -m_fieldWidthMeters / 2.0 : 0.0;
    double yMax = centered ? m_fieldWidthMeters / 2.0 : m_fieldWidthMeters;
    bool outOfBounds = x < xMin - m_fieldBoundsMarginMeters ||
                       x > xMax + m_fieldBoundsMarginMeters ||
                       y < yMin - m_fieldBoundsMarginMeters ||
                       y > yMax + m_fieldBoundsMarginMeters;
    if (outOfBounds) {
      flags |= REJECT_FIELD_BOUNDS;
    }
  }
  return flags;
}

wpi::util::array<double, 3> PoseEstimateConfig::Compute(
    const PoseEstimate& estimate) const {
  double scale = 1.0;
  if (m_distanceExponent != 0) {
    if (!std::isfinite(estimate.avgTagDistance.value()) ||
        estimate.avgTagDistance.value() <= 0) {
      return {UNTRUSTED_XY.value(), UNTRUSTED_XY.value(),
              UNTRUSTED_THETA.value()};
    }
    double distance = std::clamp(estimate.avgTagDistance.value(),
                                 m_minScalingDistance, m_maxScalingDistance);
    scale *= std::pow(distance, m_distanceExponent);
  }
  if (m_tagCountExponent != 0 && estimate.fieldedTagCount > 1) {
    scale /= std::pow(estimate.fieldedTagCount, m_tagCountExponent);
  }
  double xy =
      m_xyStdDev >= UNTRUSTED_XY.value()
          ? UNTRUSTED_XY.value()
          : std::clamp(m_xyStdDev * scale, m_minXYStdDev, m_maxXYStdDev);
  double theta = m_thetaStdDev >= UNTRUSTED_THETA.value()
                     ? UNTRUSTED_THETA.value()
                     : std::clamp(m_thetaStdDev * scale, m_minThetaStdDev,
                                  m_maxThetaStdDev);
  return {xy, xy, theta};
}

}  // namespace wpi::limelight
