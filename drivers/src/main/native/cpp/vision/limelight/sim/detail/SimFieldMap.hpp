// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Eigen/Geometry>

#include "Json.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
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

 private:
  static Eigen::Matrix3d OrthonormalizeRotation(const std::vector<double>& t) {
    Eigen::Vector3d x{t[0], t[4], t[8]};
    Eigen::Vector3d y{t[1], t[5], t[9]};
    Eigen::Vector3d z{t[2], t[6], t[10]};
    if (!x.allFinite() || !y.allFinite() || !z.allFinite() || x.norm() < 0.5 ||
        y.norm() < 0.5 || z.norm() < 0.5) {
      throw std::invalid_argument("tag transform has invalid rotation matrix");
    }
    x.normalize();
    y -= x.dot(y) * x;
    if (!y.allFinite() || y.norm() < 0.5) {
      throw std::invalid_argument(
          "tag transform has degenerate rotation matrix");
    }
    y.normalize();
    Eigen::Vector3d cz = x.cross(y);
    if (cz.dot(z) <= 0.0) {
      throw std::invalid_argument("tag transform rotation is not right-handed");
    }
    Eigen::Matrix3d rotation;
    rotation.col(0) = x;
    rotation.col(1) = y;
    rotation.col(2) = cz;
    return rotation;
  }
};

}  // namespace wpi::limelight::sim::detail
