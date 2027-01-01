// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <span>

#include "wpi/hal/CANAPITypes.h"

namespace wpi::hal::can {

struct StatusFrame {
  int32_t apiId;
  int32_t timeoutMs;
  uint8_t size;
};

// Check the same cached frames used for telemetry without sending a request.
// Missing, stale or malformed frames are normal when a device is offline.
bool HasFreshStatus(HAL_CANHandle handle, std::span<const StatusFrame> frames,
                    int32_t* status);

}  // namespace wpi::hal::can
