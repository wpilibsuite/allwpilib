// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string>
#include <vector>

#include "wpi/units/time.hpp"

namespace wpi::limelight {

/**
 * An OCR (text recognition) result.
 */
struct OCRTarget {
  bool valid = false;
  int regionId = -1;
  /** Recognized text */
  std::string text;
  double confidence = 0;
  double numericValue = 0;
  bool hasNumericValue = false;
  int digitCount = 0;
  std::string unit;
  bool isCounter = false;
  double ratePerMin = 0;
  int alarmState = 0;
  std::string alarmString;
  /** Bounding box [x, y, width, height] in pixels */
  std::vector<double> boundingBox;
  wpi::units::millisecond_t processingTime{0};
};

}  // namespace wpi::limelight
