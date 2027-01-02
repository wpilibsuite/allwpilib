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
struct ShutdownRegistry {
  wpi::util::spinlock mutex;
  std::vector<std::pair<void*, void (*)(void*)>> callbacks;
};

ShutdownRegistry& GetShutdownRegistry() {
  // Support registration from global constructors regardless of link order.
  static ShutdownRegistry registry;
  return registry;
}
}  // namespace

extern "C" {

void HAL_Shutdown(void) {
  auto& registry = GetShutdownRegistry();
  std::vector<std::pair<void*, void (*)(void*)>> callbacks;
  {
    std::scoped_lock lock{registry.mutex};
    callbacks.swap(registry.callbacks);
  }
  for (auto&& [param, func] : std::views::reverse(callbacks)) {
    func(param);
  }
}

void HAL_OnShutdown(void* param, void (*func)(void*)) {
  auto& registry = GetShutdownRegistry();
  std::scoped_lock lock{registry.mutex};
  registry.callbacks.emplace_back(param, func);
}

}  // extern "C"
