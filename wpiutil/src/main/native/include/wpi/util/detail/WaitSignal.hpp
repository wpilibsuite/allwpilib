// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <semaphore>

#include "wpi/util/function_ref.hpp"

namespace wpi::util::detail {

/**
 * Runs an operation with a one-shot signal for synchronization tests.
 * Only the calling thread can trigger the signal. If the operation skips
 * the wait, release the peer on return so the test can report the failure.
 *
 * @param signal Semaphore to release exactly once.
 * @param operation Operation expected to reach SignalWait().
 * @return True if the operation reached the wait.
 */
[[nodiscard]]
bool ObserveWait(std::binary_semaphore& signal, function_ref<void()> operation);

/** Signals the current observer when a blocking wait is necessary. */
void SignalWait();

}  // namespace wpi::util::detail
