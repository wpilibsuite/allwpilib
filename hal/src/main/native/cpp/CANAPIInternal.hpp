// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/hal/CANAPITypes.h"

namespace wpi::hal::can {
#ifndef __FIRST_SYSTEMCORE__
int32_t GetCANModuleFromHandle(HAL_CANHandle handle, int32_t* status);
bool IsInMessageCallback();
#else
constexpr bool IsInMessageCallback() {
  return false;
}
#endif

// Return whether a timer was installed or updated, independently of transmit
// status. For one-shot requests, optionally timestamp the actual dispatch
// after waiting for the send lock and (on Systemcore) the CAN write loop.
bool WriteCANPacket(HAL_CANHandle handle, int32_t apiId,
                    const HAL_CANMessage* message, int32_t periodMs,
                    int32_t* status, bool remote = false,
                    int64_t* sendTime = nullptr);

// Fixed-length protocols must reject a malformed frame before it replaces
// the last valid sample. A negative expectedSize accepts any CAN payload.
void ReadCANPacketTimeout(HAL_CANHandle handle, int32_t apiId,
                          HAL_CANReceiveMessage* message, int64_t timeoutMs,
                          int32_t expectedSize, int32_t* status);
}  // namespace wpi::hal::can
