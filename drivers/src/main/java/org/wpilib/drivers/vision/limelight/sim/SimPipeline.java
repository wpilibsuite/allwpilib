// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import java.util.Map;

/** The parts of a .vpr pipeline file the simulation uses. Keys match the camera's file format. */
final class SimPipeline {
  static final String FIDUCIAL_TYPE = "pipe_fiducial";

  final String type;
  final double tagSizeMeters;
  final int[] idFilter;
  final double cropXMin;
  final double cropXMax;
  final double cropYMin;
  final double cropYMax;

  final double[] poi;
  final boolean useMapPoi;
  final int sortMode;
  final boolean sendCorners;
  final double crossAx;
  final double crossAy;
  final double crossAa;
  final double crossBx;
  final double crossBy;
  final double crossBa;
  final boolean dualCrosshair;
  final double perspectiveH;
  final double perspectiveV;

  private SimPipeline(String type, Map<String, Object> m) {
    this.type = type;
    tagSizeMeters = Json.number(m, "fiducial_size", 165.1) / 1000.0;
    double[] filters = Json.numbers(m, "fiducial_idfilters");
    idFilter = new int[filters.length];
    for (int i = 0; i < idFilter.length; i++) {
      idFilter[i] = (int) filters[i];
    }
    cropXMin = Json.number(m, "crop_x_min", -1);
    cropXMax = Json.number(m, "crop_x_max", 1);
    cropYMin = Json.number(m, "crop_y_min", -1);
    cropYMax = Json.number(m, "crop_y_max", 1);
    poi =
        new double[] {Json.number(m, "tsf", 0), Json.number(m, "tss", 0), Json.number(m, "tsu", 0)};
    useMapPoi = Json.number(m, "use_fmap_poi", 0) != 0;
    sortMode = (int) Json.number(m, "contour_sort_final", 0);
    sendCorners = Json.number(m, "send_corners", 0) != 0;
    crossAx = Json.number(m, "cross_a_x", 0);
    crossAy = Json.number(m, "cross_a_y", 0);
    crossAa = Json.number(m, "cross_a_a", 1);
    crossBx = Json.number(m, "cross_b_x", 0);
    crossBy = Json.number(m, "cross_b_y", 0);
    crossBa = Json.number(m, "cross_b_a", 1);
    dualCrosshair = Json.number(m, "calibration_type", 0) != 0;
    perspectiveH = Json.number(m, "crop_perspective_h", 0);
    perspectiveV = Json.number(m, "crop_perspective_v", 0);
  }

  static SimPipeline defaultAprilTag() {
    return new SimPipeline(FIDUCIAL_TYPE, Map.of());
  }

  static SimPipeline parse(String contents) {
    SimPipeline parsed = tryParse(contents);
    return parsed != null ? parsed : new SimPipeline("pipe_unknown", Map.of());
  }

  @SuppressWarnings("unchecked")
  static SimPipeline tryParse(String contents) {
    Object root;
    try {
      root = Json.parse(contents);
    } catch (IllegalArgumentException ex) {
      return null;
    }
    if (!(root instanceof Map<?, ?> map)) {
      return null;
    }
    Map<String, Object> m = (Map<String, Object>) map;
    return new SimPipeline(Json.string(m, "pipeline_type", "pipe_color"), m);
  }

  boolean isAprilTag() {
    return FIDUCIAL_TYPE.equals(type);
  }

  boolean allowsId(int id) {
    if (idFilter.length == 0) {
      return true;
    }
    for (int allowed : idFilter) {
      if (allowed == id) {
        return true;
      }
    }
    return false;
  }

  double[] crosshair(double normalizedArea) {
    if (!dualCrosshair || crossAa == crossBa) {
      return new double[] {crossAx, crossAy};
    }
    double fraction = Math.clamp((normalizedArea - crossAa) / (crossBa - crossAa), 0.0, 1.0);
    return new double[] {
      crossAx + fraction * (crossBx - crossAx), crossAy + fraction * (crossBy - crossAy)
    };
  }
}
