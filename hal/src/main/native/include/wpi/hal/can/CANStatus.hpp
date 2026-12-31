// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <span>

#include "wpi/hal/CANAPI.h"
#include "wpi/hal/Errors.h"

namespace wpi::hal::can {

struct StatusFrame {
  int32_t apiId;
  int32_t timeoutMs;
  uint8_t size;
};

// Check the same cached frames used for telemetry without sending a request.
// Missing, stale or malformed frames are normal when a device is offline.
inline bool HasFreshStatus(HAL_CANHandle handle,
                           std::span<const StatusFrame> frames,
                           int32_t* status) {
  *status = 0;
  for (auto frame : frames) {
    HAL_CANReceiveMessage message{};
    int32_t readStatus = 0;
    HAL_ReadCANPacketTimeout(handle, frame.apiId, &message, frame.timeoutMs,
                             &readStatus);
    if (readStatus == 0 && message.message.dataSize == frame.size) {
      return true;
    }
    if (readStatus == HAL_HANDLE_ERROR) {
      *status = readStatus;
      return false;
    }
  }
  return false;
}

}  // namespace wpi::hal::can
