// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstdint>
#include <span>

#include "wpi/drivers/vision/limelight/LimelightResults.hpp"

namespace wpi::limelight::detail {

void DecodeResults(std::span<const uint8_t> envelope, LimelightResults& out);

}  // namespace wpi::limelight::detail
