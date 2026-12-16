// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "detail/Json.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/math/linalg/EigenCore.hpp"
#include "wpi/units/length.hpp"

namespace wpi::limelight::sim::detail {

/**
 * One AprilTag entry from a field map. The point of interest is an optional
 * offset from the tag center in the tag frame (forward, left, up, in meters).
 */
struct SimTag {
  int id = -1;
  std::string family;
  double sizeMeters = 0.1651;
  wpi::math::Pose3d poseFieldCenter;
  std::vector<double> poi;
};

/** A parsed .fmap file: the tags in field-center coordinates and field size. */
struct SimFieldMap {
  std::vector<SimTag> tags;
  double fieldLengthMeters = 16.541;
  double fieldWidthMeters = 8.069;

  static SimFieldMap Parse(std::string_view contents) {
    JsonValue root = ParseJson(contents);
    if (!root.is_object()) {
      throw std::invalid_argument("field map root must be an object");
    }
    const JsonObject& m = root.get_object();
    SimFieldMap out;
    out.fieldLengthMeters = JsonNumber(m, "fieldlength", 16.541);
    out.fieldWidthMeters = JsonNumber(m, "fieldwidth", 8.069);
    const JsonValue* fiducials = JsonFind(m, "fiducials");
    if (fiducials == nullptr || !fiducials->is_array()) {
      throw std::invalid_argument("field map has no fiducials array");
    }
    for (const JsonValue& item : fiducials->get_array()) {
      if (!item.is_object()) {
        continue;
      }
      const JsonObject& t = item.get_object();
      std::vector<double> transform = JsonNumbers(t, "transform");
      if (transform.size() != 16) {
        continue;
      }
      Eigen::Matrix3d rotation = OrthonormalizeRotation(transform);
      wpi::math::Pose3d pose{
          wpi::math::Translation3d{wpi::units::meter_t{transform[3]},
                                   wpi::units::meter_t{transform[7]},
                                   wpi::units::meter_t{transform[11]}},
          wpi::math::Rotation3d{rotation}};
      std::vector<double> poi = JsonNumbers(t, "poi");
      if (poi.size() != 3) {
        poi.clear();
      }
      out.tags.push_back(
          SimTag{JsonInt(t, "id", -1),
                 JsonString(t, "family", "apriltag3_36h11_classic"),
                 JsonNumber(t, "size", 165.1) / 1000.0, pose, std::move(poi)});
    }
    return out;
  }

  static std::array<wpi::math::Translation3d, 4> TagCorners(const SimTag& tag,
                                                            double half) {
    const std::array<std::array<double, 3>, 4> offsets{{{0.0, half, -half},
                                                        {0.0, -half, -half},
                                                        {0.0, -half, half},
                                                        {0.0, half, half}}};
    std::array<wpi::math::Translation3d, 4> out;
    for (size_t i = 0; i < 4; ++i) {
      out[i] =
          tag.poseFieldCenter
              .TransformBy(wpi::math::Transform3d{
                  wpi::math::Translation3d{wpi::units::meter_t{offsets[i][0]},
                                           wpi::units::meter_t{offsets[i][1]},
                                           wpi::units::meter_t{offsets[i][2]}},
                  wpi::math::Rotation3d{}})
              .Translation();
    }
    return out;
  }

 private:
  static Eigen::Matrix3d OrthonormalizeRotation(
      const std::vector<double>& transform) {
    double x0 = transform[0];
    double x1 = transform[4];
    double x2 = transform[8];
    double y0 = transform[1];
    double y1 = transform[5];
    double y2 = transform[9];
    double z0 = transform[2];
    double z1 = transform[6];
    double z2 = transform[10];
    double nx = std::sqrt(x0 * x0 + x1 * x1 + x2 * x2);
    double ny = std::sqrt(y0 * y0 + y1 * y1 + y2 * y2);
    double nz = std::sqrt(z0 * z0 + z1 * z1 + z2 * z2);
    if (!std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz) ||
        nx < 0.5 || ny < 0.5 || nz < 0.5) {
      throw std::invalid_argument("tag transform has invalid rotation matrix");
    }
    x0 /= nx;
    x1 /= nx;
    x2 /= nx;
    double dot = x0 * y0 + x1 * y1 + x2 * y2;
    y0 -= dot * x0;
    y1 -= dot * x1;
    y2 -= dot * x2;
    double ny2 = std::sqrt(y0 * y0 + y1 * y1 + y2 * y2);
    if (!std::isfinite(ny2) || ny2 < 0.5) {
      throw std::invalid_argument(
          "tag transform has degenerate rotation matrix");
    }
    y0 /= ny2;
    y1 /= ny2;
    y2 /= ny2;
    double cz0 = x1 * y2 - x2 * y1;
    double cz1 = x2 * y0 - x0 * y2;
    double cz2 = x0 * y1 - x1 * y0;
    if (cz0 * z0 + cz1 * z1 + cz2 * z2 <= 0.0) {
      throw std::invalid_argument("tag transform rotation is not right-handed");
    }
    Eigen::Matrix3d rotation;
    rotation(0, 0) = x0;
    rotation(1, 0) = x1;
    rotation(2, 0) = x2;
    rotation(0, 1) = y0;
    rotation(1, 1) = y1;
    rotation(2, 1) = y2;
    rotation(0, 2) = cz0;
    rotation(1, 2) = cz1;
    rotation(2, 2) = cz2;
    return rotation;
  }
};

}  // namespace wpi::limelight::sim::detail
