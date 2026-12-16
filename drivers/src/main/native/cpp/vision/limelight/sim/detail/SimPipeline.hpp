// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "detail/Json.hpp"

namespace wpi::limelight::sim::detail {

/**
 * The parts of a .vpr pipeline file the simulation uses. Keys match the
 * camera's file format.
 */
struct SimPipeline {
  static constexpr std::string_view kFiducialType = "pipe_fiducial";

  std::string type{kFiducialType};
  double tagSizeMeters = 0.1651;
  std::vector<int> idFilter;
  double cropXMin = -1.0;
  double cropXMax = 1.0;
  double cropYMin = -1.0;
  double cropYMax = 1.0;
  std::array<double, 3> poi{0.0, 0.0, 0.0};
  bool useMapPoi = false;
  int sortMode = 0;
  bool sendCorners = false;
  double crossAx = 0.0;
  double crossAy = 0.0;
  double crossAa = 1.0;
  double crossBx = 0.0;
  double crossBy = 0.0;
  double crossBa = 1.0;
  bool dualCrosshair = false;
  double perspectiveH = 0.0;
  double perspectiveV = 0.0;

  static SimPipeline DefaultAprilTag() { return SimPipeline{}; }

  static SimPipeline Parse(std::string_view contents) {
    SimPipeline out;
    if (TryParse(contents, out)) {
      return out;
    }
    SimPipeline unknown;
    unknown.type = "pipe_unknown";
    return unknown;
  }

  static bool TryParse(std::string_view contents, SimPipeline& out) {
    JsonValue root;
    try {
      root = ParseJson(contents);
    } catch (const std::invalid_argument&) {
      return false;
    }
    if (!root.is_object()) {
      return false;
    }
    const JsonObject& m = root.get_object();
    SimPipeline p;
    p.type = JsonString(m, "pipeline_type", "pipe_color");
    p.tagSizeMeters = JsonNumber(m, "fiducial_size", 165.1) / 1000.0;
    std::vector<double> filters = JsonNumbers(m, "fiducial_idfilters");
    p.idFilter.reserve(filters.size());
    for (double f : filters) {
      if (std::isfinite(f)) {
        p.idFilter.push_back(SafeInt(f));
      }
    }
    p.cropXMin = JsonNumber(m, "crop_x_min", -1.0);
    p.cropXMax = JsonNumber(m, "crop_x_max", 1.0);
    p.cropYMin = JsonNumber(m, "crop_y_min", -1.0);
    p.cropYMax = JsonNumber(m, "crop_y_max", 1.0);
    p.poi = {JsonNumber(m, "tsf", 0.0), JsonNumber(m, "tss", 0.0),
             JsonNumber(m, "tsu", 0.0)};
    p.useMapPoi = JsonNumber(m, "use_fmap_poi", 0.0) != 0.0;
    p.sortMode = JsonInt(m, "contour_sort_final", 0);
    p.sendCorners = JsonNumber(m, "send_corners", 0.0) != 0.0;
    p.crossAx = JsonNumber(m, "cross_a_x", 0.0);
    p.crossAy = JsonNumber(m, "cross_a_y", 0.0);
    p.crossAa = JsonNumber(m, "cross_a_a", 1.0);
    p.crossBx = JsonNumber(m, "cross_b_x", 0.0);
    p.crossBy = JsonNumber(m, "cross_b_y", 0.0);
    p.crossBa = JsonNumber(m, "cross_b_a", 1.0);
    p.dualCrosshair = JsonNumber(m, "calibration_type", 0.0) != 0.0;
    p.perspectiveH = JsonNumber(m, "crop_perspective_h", 0.0);
    p.perspectiveV = JsonNumber(m, "crop_perspective_v", 0.0);
    out = std::move(p);
    return true;
  }

  bool IsAprilTag() const { return type == kFiducialType; }

  bool AllowsId(int id) const {
    if (idFilter.empty()) {
      return true;
    }
    return std::ranges::find(idFilter, id) != idFilter.end();
  }

  std::array<double, 2> Crosshair(double normalizedArea) const {
    if (!dualCrosshair || crossAa == crossBa) {
      return {crossAx, crossAy};
    }
    double fraction = (normalizedArea - crossAa) / (crossBa - crossAa);
    fraction = std::clamp(fraction, 0.0, 1.0);
    return {crossAx + fraction * (crossBx - crossAx),
            crossAy + fraction * (crossBy - crossAy)};
  }
};

}  // namespace wpi::limelight::sim::detail
