// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include "wpi/hal/can/CANStatus.hpp"

namespace wpi::hal::can::revpdh {

inline constexpr int32_t PDH_STATUS_0_FRAME_API = 0x60;
inline constexpr int32_t PDH_STATUS_1_FRAME_API = 0x61;
inline constexpr int32_t PDH_STATUS_2_FRAME_API = 0x62;
inline constexpr int32_t PDH_STATUS_3_FRAME_API = 0x63;
inline constexpr int32_t PDH_STATUS_4_FRAME_API = 0x64;

inline constexpr int32_t TimeoutMs = 40;
inline constexpr StatusFrame StatusFrames[] = {
    {PDH_STATUS_0_FRAME_API, TimeoutMs, 8},
    {PDH_STATUS_1_FRAME_API, TimeoutMs, 8},
    {PDH_STATUS_2_FRAME_API, TimeoutMs, 8},
    {PDH_STATUS_3_FRAME_API, TimeoutMs, 8},
    {PDH_STATUS_4_FRAME_API, TimeoutMs, 8},
};

}  // namespace wpi::hal::can::revpdh
