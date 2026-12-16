// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <vector>

#include "wpi/units/angle.hpp"

namespace wpi::limelight {

/**
 * The active camera intrinsics, scaled to the current processing resolution.
 */
struct CameraIntrinsics {
  /** True if the camera is using a custom calibration */
  bool customCalibration = false;
  /** Horizontal field of view in degrees */
  wpi::units::degree_t hfov{0.0};
  /** Vertical field of view in degrees */
  wpi::units::degree_t vfov{0.0};
  /** Processing-resolution width in pixels */
  double resolutionWidthPixels = 0;
  /** Processing-resolution height in pixels */
  double resolutionHeightPixels = 0;
  /** Row-major 3x3 camera matrix [fx, 0, cx, 0, fy, cy, 0, 0, 1] */
  std::vector<double> cameraMatrix;
  /** OpenCV distortion coefficients */
  std::vector<double> distortionCoefficients;
};

}  // namespace wpi::limelight
