// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/detail/WaitSignal.hpp"

#include <utility>

#include "wpi/util/scope"

namespace wpi::util::detail {

static thread_local std::binary_semaphore* gWaitSignal;

bool ObserveWait(std::binary_semaphore& signal,
                 function_ref<void()> operation) {
  auto previous = std::exchange(gWaitSignal, &signal);
  scope_exit restore{[previous] {
    SignalWait();
    gWaitSignal = previous;
  }};
  operation();
  return !gWaitSignal;
}

std::binary_semaphore* TakeWaitSignal() {
  return std::exchange(gWaitSignal, nullptr);
}

void SignalWait() {
  if (auto signal = TakeWaitSignal()) {
    signal->release();
  }
}

}  // namespace wpi::util::detail
