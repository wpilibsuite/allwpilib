// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/detail/WaitSignal.hpp"

#include <utility>

#include "wpi/util/scope"

namespace wpi::util::detail {

static thread_local std::binary_semaphore* gWaitSignal;
static thread_local function_ref<void(std::thread&)> gThreadJoiner;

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

void SignalWait() {
  if (auto signal = std::exchange(gWaitSignal, nullptr)) {
    signal->release();
  }
}

void WithThreadJoiner(function_ref<void(std::thread&)> joiner,
                      function_ref<void()> operation) {
  auto previous = std::exchange(gThreadJoiner, joiner);
  scope_exit restore{[previous] { gThreadJoiner = previous; }};
  operation();
}

void JoinThread(std::thread& thread) {
  if (gThreadJoiner) {
    gThreadJoiner(thread);
  } else {
    thread.join();
  }
}

}  // namespace wpi::util::detail
