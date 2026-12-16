// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <string_view>

#include "wpi/drivers/vision/limelight/PoseEstimateConfig.hpp"

namespace wpi::limelight::detail {

inline constexpr std::array<int, 12> kRejectionFlags{
    PoseEstimateConfig::REJECT_TAG_COUNT,
    PoseEstimateConfig::REJECT_AMBIGUITY,
    PoseEstimateConfig::REJECT_TAG_DISTANCE,
    PoseEstimateConfig::REJECT_TAG_AREA,
    PoseEstimateConfig::REJECT_FIELD_BOUNDS,
    PoseEstimateConfig::REJECT_DECODE_ERROR,
    PoseEstimateConfig::REJECT_NONFINITE,
    PoseEstimateConfig::REJECT_NO_TIMESTAMP,
    PoseEstimateConfig::REJECT_MISSING_POSE,
    PoseEstimateConfig::REJECT_BAD_METADATA,
    PoseEstimateConfig::REJECT_NO_FIELDED_TAGS,
    PoseEstimateConfig::REJECT_STALE};

inline constexpr std::array<std::string_view, 12> kRejectionNames{
    "TAG_COUNT",    "AMBIGUITY",    "TAG_DISTANCE",    "TAG_AREA",
    "FIELD_BOUNDS", "DECODE_ERROR", "NONFINITE",       "NO_TIMESTAMP",
    "MISSING_POSE", "BAD_METADATA", "NO_FIELDED_TAGS", "STALE"};

}  // namespace wpi::limelight::detail
