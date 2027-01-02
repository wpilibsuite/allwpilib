// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/can/CANStatus.hpp"

#include "CANAPIInternal.hpp"
#include "wpi/hal/Errors.h"

namespace wpi::hal::can {

bool HasFreshStatus(HAL_CANHandle handle, std::span<const StatusFrame> frames,
                    int32_t* status) {
  *status = 0;
  for (auto frame : frames) {
    HAL_CANReceiveMessage message{};
    int32_t readStatus = 0;
    // Reject malformed packets before they replace cached telemetry.
    ReadCANPacketTimeout(handle, frame.apiId, &message, frame.timeoutMs,
                         frame.size, &readStatus);
    if (readStatus == 0) {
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
