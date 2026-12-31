// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <expected>
#include <memory>
#include <string_view>
#include <utility>

#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/IndexedHandleResource.hpp"

namespace wpi::hal {

/** Indexed handles for a separate range of module numbers on each CAN bus. */
template <typename THandle, typename TStruct, int16_t numBuses,
          int16_t modulesPerBus, HAL_HandleEnum type, int firstModule = 0>
class CANHandleResource {
 public:
  std::expected<std::pair<THandle, std::shared_ptr<TStruct>>, HAL_Status>
  Allocate(int32_t busId, int32_t module, std::string_view name) {
    if (busId < 0 || busId >= numBuses) {
      return std::unexpected(HAL_PARAMETER_OUT_OF_RANGE);
    }
    // Check before flattening so an invalid ID cannot alias an adjacent bus.
    if (module < firstModule || module >= firstModule + modulesPerBus) {
      return std::unexpected(
          MakeErrorIndexOutOfRange(HAL_RESOURCE_OUT_OF_RANGE, name, firstModule,
                                   firstModule + modulesPerBus - 1, module));
    }
    int index = busId * modulesPerBus + module - firstModule;
    // Keep the original module number in duplicate allocation diagnostics.
    return m_handles.Allocate(index, name, module - index);
  }

  std::shared_ptr<TStruct> Get(THandle handle) { return m_handles.Get(handle); }

  void Free(THandle handle) { m_handles.Free(handle); }

 private:
  IndexedHandleResource<THandle, TStruct, numBuses * modulesPerBus, type>
      m_handles;
};

}  // namespace wpi::hal
