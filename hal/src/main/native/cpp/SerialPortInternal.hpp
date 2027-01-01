// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#ifdef __FIRST_SYSTEMCORE__

#include <poll.h>

#include <chrono>
#include <functional>

#include "wpi/hal/SerialPort.h"

namespace wpi::hal {

// Per-port overrides for testing deadlines with a real pseudo-terminal.
struct SerialPortTestHooks {
  std::function<std::chrono::steady_clock::time_point()> now;
  std::function<int(pollfd*, int)> poll;
};

/** Installs clock and readiness callbacks for the lifetime of a test port. */
void SetSerialPortTestHooks(HAL_SerialPortHandle handle,
                            SerialPortTestHooks hooks);

}  // namespace wpi::hal

#endif
