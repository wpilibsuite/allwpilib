// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <span>

#include "wpi/drivers/vision/limelight/sim/LimelightHardware.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/units/angle.hpp"

namespace wpi::limelight::sim::detail {

/**
 * Pinhole camera model with OpenCV distortion. 3D points are in the camera's
 * right-handed NWU frame (x forward, y left, z up), pixels use top-left origin
 * (+u right, +v down), and targeting angles (tx, ty) use the centered Limelight
 * optical frame (+tx right, +ty up).
 */
class SimCamera {
 public:
  int width = 0;
  int height = 0;

  explicit SimCamera(const LimelightHardware& hardware)
      : SimCamera(hardware.GetWidthPixels(), hardware.GetHeightPixels(),
                  hardware.GetCameraMatrix(), hardware.GetDistortion()) {}

  SimCamera(int widthPixels, int heightPixels,
            std::span<const double> cameraMatrix,
            std::span<const double> distortion)
      : width(widthPixels),
        height(heightPixels),
        m_fx(cameraMatrix[0]),
        m_fy(cameraMatrix[4]),
        m_cx(cameraMatrix[2]),
        m_cy(cameraMatrix[5]),
        m_k1(distortion.size() > 0 ? distortion[0] : 0.0),
        m_k2(distortion.size() > 1 ? distortion[1] : 0.0),
        m_p1(distortion.size() > 2 ? distortion[2] : 0.0),
        m_p2(distortion.size() > 3 ? distortion[3] : 0.0),
        m_k3(distortion.size() > 4 ? distortion[4] : 0.0),
        m_maxMonotonicR2(ComputeMaxMonotonicR2()) {}

  double FocalLengthPixels() const { return (m_fx + m_fy) / 2.0; }

  double HfovDegrees() const {
    return wpi::units::degree_t{
        wpi::units::radian_t{2.0 * std::atan(width / (2.0 * m_fx))}}
        .value();
  }

  double VfovDegrees() const {
    return wpi::units::degree_t{
        wpi::units::radian_t{2.0 * std::atan(height / (2.0 * m_fy))}}
        .value();
  }

  std::optional<std::array<double, 2>> Project(
      const wpi::math::Translation3d& pointCameraSpace) const {
    double depth = pointCameraSpace.X().value();
    if (depth < 1e-3) {
      return std::nullopt;
    }
    double a = -pointCameraSpace.Y().value() / depth;
    double b = -pointCameraSpace.Z().value() / depth;
    double r2 = a * a + b * b;
    if (r2 > m_maxMonotonicR2) {
      return std::nullopt;
    }
    double radial = 1.0 + m_k1 * r2 + m_k2 * r2 * r2 + m_k3 * r2 * r2 * r2;
    if (radial <= 0.0) {
      return std::nullopt;
    }
    double ad = a * radial + 2.0 * m_p1 * a * b + m_p2 * (r2 + 2.0 * a * a);
    double bd = b * radial + m_p1 * (r2 + 2.0 * b * b) + 2.0 * m_p2 * a * b;
    return std::array<double, 2>{m_fx * ad + m_cx, m_fy * bd + m_cy};
  }

  std::array<double, 3> Unproject(double u, double v) const {
    double ad = (u - m_cx) / m_fx;
    double bd = (v - m_cy) / m_fy;
    double a = ad;
    double b = bd;
    for (int i = 0; i < 10; ++i) {
      double r2 = a * a + b * b;
      double radial = 1.0 + m_k1 * r2 + m_k2 * r2 * r2 + m_k3 * r2 * r2 * r2;
      if (std::abs(radial) < 1e-6) {
        break;
      }
      double da = 2.0 * m_p1 * a * b + m_p2 * (r2 + 2.0 * a * a);
      double db = m_p1 * (r2 + 2.0 * b * b) + 2.0 * m_p2 * a * b;
      a = (ad - da) / radial;
      b = (bd - db) / radial;
    }
    return {1.0, -a, -b};
  }

  std::array<double, 2> NormalizedToPixel(double nx, double ny) const {
    return {nx * (0.5 * width) + 0.5 * width - 0.5,
            -ny * (0.5 * height) + 0.5 * height - 0.5};
  }

  std::array<double, 2> PixelToDegrees(double u, double v) const {
    std::array<double, 3> ray = Unproject(u, v);
    return {
        wpi::units::degree_t{wpi::units::radian_t{std::atan(-ray[1])}}.value(),
        wpi::units::degree_t{wpi::units::radian_t{std::atan(ray[2])}}.value()};
  }

  double TxDegrees(const wpi::math::Translation3d& pointCameraSpace) const {
    return wpi::units::degree_t{
        wpi::units::radian_t{std::atan2(-pointCameraSpace.Y().value(),
                                        pointCameraSpace.X().value())}}
        .value();
  }

  double TyDegrees(const wpi::math::Translation3d& pointCameraSpace) const {
    return wpi::units::degree_t{
        wpi::units::radian_t{std::atan2(pointCameraSpace.Z().value(),
                                        pointCameraSpace.X().value())}}
        .value();
  }

  bool Inside(const std::array<double, 2>& pixel) const {
    return pixel[0] >= 0.0 && pixel[0] <= width && pixel[1] >= 0.0 &&
           pixel[1] <= height;
  }

  double AreaPercent(
      const std::array<std::array<double, 2>, 4>& corners) const {
    double sum = 0.0;
    for (size_t i = 0; i < corners.size(); ++i) {
      const auto& p = corners[i];
      const auto& q = corners[(i + 1) % corners.size()];
      sum += p[0] * q[1] - q[0] * p[1];
    }
    return std::abs(sum) / 2.0 /
           (static_cast<double>(width) * static_cast<double>(height)) * 100.0;
  }

 private:
  double ComputeMaxMonotonicR2() const {
    if (m_k1 == 0.0 && m_k2 == 0.0 && m_p1 == 0.0 && m_p2 == 0.0 &&
        m_k3 == 0.0) {
      return std::numeric_limits<double>::infinity();
    }
    constexpr double kMaxR = 4.0;
    constexpr double kStep = 0.01;
    for (double r = kStep; r <= kMaxR; r += kStep) {
      double r2 = r * r;
      double r4 = r2 * r2;
      double r6 = r4 * r2;
      double radial = 1.0 + m_k1 * r2 + m_k2 * r4 + m_k3 * r6;
      double derivative =
          1.0 + 3.0 * m_k1 * r2 + 5.0 * m_k2 * r4 + 7.0 * m_k3 * r6;
      if (radial <= 0.0 || derivative <= 0.0) {
        double safeR = r - kStep;
        return safeR * safeR;
      }
    }
    return kMaxR * kMaxR;
  }

  double m_fx;
  double m_fy;
  double m_cx;
  double m_cy;
  double m_k1;
  double m_k2;
  double m_p1;
  double m_p2;
  double m_k3;
  double m_maxMonotonicR2;
};

}  // namespace wpi::limelight::sim::detail
