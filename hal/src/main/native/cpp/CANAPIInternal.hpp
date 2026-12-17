// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <functional>

#include "wpi/hal/CANAPITypes.h"
#include "wpi/util/function_ref.hpp"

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
// after reserving the frame ID and (on Systemcore) the CAN write loop.
bool WriteCANPacket(HAL_CANHandle handle, int32_t apiId,
                    const HAL_CANMessage* message, int32_t periodMs,
                    int32_t* status, bool remote = false,
                    int64_t* sendTime = nullptr);

// Manage one mutually exclusive repeating packet per handle. Switching IDs
// stops the previous packet before starting its replacement. Other periodic
// writes on this handle are independent. Publish any associated cache update
// synchronously in onScheduled before releasing the reservation, so a later
// writer cannot overtake it. The callback must not block or reenter CAN.
// Returns true if the timer was set.
bool ReplaceRepeatingPacket(HAL_CANHandle handle, int32_t apiId,
                            const HAL_CANMessage* message, int32_t periodMs,
                            int32_t* status,
                            wpi::util::function_ref<void()> onScheduled = {});

// Like HAL_CleanCAN, with a completion for the caller that closed the handle.
// Runs after the last in-flight send and timer cleanup, which may be deferred
// if a simulation callback closed the handle. If a stop is still rejected
// after one retry, completion waits for a reset or a write that supersedes
// the timer. Invalid handles are ignored.
void CleanCAN(HAL_CANHandle handle, std::function<void()> onClosed);

// During a global reset, register the same completion as CleanCAN without
// dispatching stops. The CAN table wakes all writers before stopping timers.
void PrepareForReset(HAL_CANHandle handle, std::function<void()> onClosed);

// Fixed-length protocols must reject a malformed frame before it replaces
// the last valid sample. A negative expectedSize accepts any CAN payload.
void ReadCANPacketTimeout(HAL_CANHandle handle, int32_t apiId,
                          HAL_CANReceiveMessage* message, int64_t timeoutMs,
                          int32_t expectedSize, int32_t* status);
}  // namespace wpi::hal::can
