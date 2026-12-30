// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/util/function_ref.hpp"

namespace wpi::hal::sim::detail {

/** Results of observing the calling thread's notifier acknowledgement waits. */
struct NotifierWaitResult {
  bool waited = false;
  bool timedOut = false;
};

/**
 * Observes notifier waits during a simulation test. Extends the polling
 * interval to a hang guard so a timeout cannot mask a missed notification.
 *
 * @param operation Operation that advances simulated time.
 * @return Whether the operation waited and whether any wait timed out.
 */
[[nodiscard]]
NotifierWaitResult ObserveNotifierWait(
    wpi::util::function_ref<void()> operation);

}  // namespace wpi::hal::sim::detail
