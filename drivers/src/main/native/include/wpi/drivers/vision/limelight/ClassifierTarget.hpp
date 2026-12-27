// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string>
namespace wpi::limelight {

/**
 * A neural classifier result.
 */
struct ClassifierTarget {
  /** Class index from the class list */
  int classId = -1;
  /** Human-readable class name */
  std::string className;
  /** Classification confidence (0-1) */
  double confidence = 0;
};

}  // namespace wpi::limelight
