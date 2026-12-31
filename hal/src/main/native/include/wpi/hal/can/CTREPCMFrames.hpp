// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include "wpi/hal/can/CANStatus.hpp"

namespace wpi::hal::can::ctrepcm {

inline constexpr int32_t Status1 = 0x50;
inline constexpr int32_t StatusSolFaults = 0x51;
inline constexpr int32_t StatusDebug = 0x52;
inline constexpr int32_t Control1 = 0x70;
inline constexpr int32_t Control2 = 0x71;
inline constexpr int32_t Control3 = 0x72;

inline constexpr int32_t TimeoutMs = 100;
inline constexpr StatusFrame StatusFrames[] = {
    {Status1, TimeoutMs, 8},
    {StatusSolFaults, TimeoutMs, 8},
};

}  // namespace wpi::hal::can::ctrepcm
