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

// Register cleanup at allocation so both HAL_CleanCAN and a handle reset
// release the device after all sends and timer stops have finished. If
// a stop is rejected twice, cleanup waits for a reset or a replacement.
HAL_CANHandle InitializeCAN(int32_t busId, HAL_CANManufacturer manufacturer,
                            int32_t deviceId, HAL_CANDeviceType deviceType,
                            int32_t* status, std::function<void()> onClosed);

// A handle is invalid as soon as close begins, even if cleanup is deferred.
bool IsOpen(HAL_CANHandle handle);

// Return whether a timer was installed or updated, independently of transmit
// status. For one-shot requests, optionally timestamp the actual dispatch
// after reserving the frame ID and (on Systemcore) the CAN write loop.
// beforeSend runs synchronously under the ID reservation before dispatch.
// A nonzero return cancels the send and leaves sendTime untouched.
bool WriteCANPacket(HAL_CANHandle handle, int32_t apiId,
                    const HAL_CANMessage* message, int32_t periodMs,
                    int32_t* status, bool remote = false,
                    int64_t* sendTime = nullptr,
                    wpi::util::function_ref<int32_t()> beforeSend = {});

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

// Fixed-length protocols must reject a malformed frame before it replaces
// the last valid sample. A negative expectedSize accepts any CAN payload.
void ReadCANPacketTimeout(HAL_CANHandle handle, int32_t apiId,
                          HAL_CANReceiveMessage* message, int64_t timeoutMs,
                          int32_t expectedSize, int32_t* status);
}  // namespace wpi::hal::can
