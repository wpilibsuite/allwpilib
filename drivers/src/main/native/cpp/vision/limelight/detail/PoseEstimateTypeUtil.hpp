// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string_view>

#include "wpi/drivers/vision/limelight/PoseEstimateType.hpp"

namespace wpi::limelight::detail {

constexpr bool UsesMT2(PoseEstimateType type) {
  switch (type) {
    case PoseEstimateType::MT1_WPIBLUE:
    case PoseEstimateType::MT1_WPIRED:
    case PoseEstimateType::MT1_CENTERED:
      return false;
    case PoseEstimateType::MT2_WPIBLUE:
    case PoseEstimateType::MT2_WPIRED:
    case PoseEstimateType::MT2_CENTERED:
    default:
      return true;
  }
}

constexpr std::string_view PoseEstimateTypeName(PoseEstimateType type) {
  switch (type) {
    case PoseEstimateType::MT1_WPIBLUE:
      return "MT1_WPIBLUE";
    case PoseEstimateType::MT1_WPIRED:
      return "MT1_WPIRED";
    case PoseEstimateType::MT1_CENTERED:
      return "MT1_CENTERED";
    case PoseEstimateType::MT2_WPIBLUE:
      return "MT2_WPIBLUE";
    case PoseEstimateType::MT2_WPIRED:
      return "MT2_WPIRED";
    case PoseEstimateType::MT2_CENTERED:
      return "MT2_CENTERED";
    default:
      return "UNKNOWN";
  }
}

}  // namespace wpi::limelight::detail
