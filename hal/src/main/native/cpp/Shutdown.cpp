// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <mutex>
#include <ranges>
#include <utility>
#include <vector>

#include "wpi/hal/HAL.h"
#include "wpi/util/spinlock.hpp"

namespace {
wpi::util::spinlock shutdownMutex;
std::vector<std::pair<void*, void (*)(void*)>> shutdownCallbacks;
}  // namespace

extern "C" {

void HAL_Shutdown(void) {
  std::vector<std::pair<void*, void (*)(void*)>> callbacks;
  {
    std::scoped_lock lock{shutdownMutex};
    callbacks.swap(shutdownCallbacks);
  }
  for (auto&& [param, func] : std::views::reverse(callbacks)) {
    func(param);
  }
}

void HAL_OnShutdown(void* param, void (*func)(void*)) {
  std::scoped_lock lock{shutdownMutex};
  shutdownCallbacks.emplace_back(param, func);
}

}  // extern "C"
