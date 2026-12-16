// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/handles/HandlesInternal.hpp"

#include <algorithm>
#include <atomic>

#include "wpi/util/SmallVector.hpp"
#include "wpi/util/mutex.hpp"
#include "wpi/util/scope"

namespace wpi::hal {
static wpi::util::SmallVector<HandleBase*, 32>* globalHandles = nullptr;
static wpi::util::mutex globalHandleMutex;
static std::atomic<int> activeResets{0};
HandleBase::HandleBase() {
  static wpi::util::SmallVector<HandleBase*, 32> gH;
  std::scoped_lock lock(globalHandleMutex);
  if (!globalHandles) {
    globalHandles = &gH;
  }

  auto index = std::find(globalHandles->begin(), globalHandles->end(), this);
  if (index == globalHandles->end()) {
    globalHandles->push_back(this);
  } else {
    *index = this;
  }
}
HandleBase::~HandleBase() {
  std::scoped_lock lock(globalHandleMutex);
  auto index = std::find(globalHandles->begin(), globalHandles->end(), this);
  if (index != globalHandles->end()) {
    *index = nullptr;
  }
}
void HandleBase::ResetHandles() {
  m_version++;
  if (m_version > 255) {
    m_version = 0;
  }
}
bool HandleBase::IsResettingHandles() {
  return activeResets != 0;
}
void HandleBase::ResetGlobalHandles() {
  // Callbacks may trigger another reset while the registry is unlocked.
  ++activeResets;
  wpi::util::scope_exit finish{[] { --activeResets; }};
  std::unique_lock lock(globalHandleMutex);
  for (auto&& i : *globalHandles) {
    if (i != nullptr) {
      lock.unlock();
      i->ResetHandles();
      lock.lock();
    }
  }
}
HAL_Handle createHandle(int16_t index, HAL_HandleEnum handleType,
                        int16_t version) {
  if (index < 0) {
    return HAL_INVALID_HANDLE;
  }
  uint8_t hType = static_cast<uint8_t>(handleType);
  if (hType == 0 || hType > 127) {
    return HAL_INVALID_HANDLE;
  }
  // set last 8 bits, then shift to first 8 bits
  HAL_Handle handle = hType;
  handle = handle << 8;
  handle += static_cast<uint8_t>(version);
  handle = handle << 16;
  // add index to set last 16 bits
  handle += index;
  return handle;
}
}  // namespace wpi::hal
