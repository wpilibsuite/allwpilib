// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/REVPH.h"

#include <string>

#include "HALInitializer.hpp"
#include "PortsInternal.hpp"
#include "mockdata/REVPHDataInternal.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/CANHandleResource.hpp"
#include "wpi/hal/simulation/CanData.h"
#include "wpi/util/SmallVector.hpp"

using namespace wpi::hal;

namespace {
struct PCM {
  int32_t index;
  wpi::util::mutex lock;
  std::string previousAllocation;
};
}  // namespace

using Handles = CANHandleResource<HAL_REVPHHandle, PCM, NUM_CAN_BUSES,
                                  NUM_REVPH_MODULES, HAL_HandleEnum::REV_PH, 1>;
static Handles* pcmHandles;

namespace wpi::hal::init {
void InitializeREVPH() {
  static Handles handles;
  pcmHandles = &handles;
}
}  // namespace wpi::hal::init

HAL_REVPHHandle HAL_InitializeREVPH(int32_t busId, int32_t module,
                                    const char* allocationLocation,
                                    int32_t* status) {
  wpi::hal::init::CheckInit();
  auto resource = pcmHandles->Allocate(busId, module, "REV PH");
  if (!resource) {
    *status = resource.error();
    return HAL_INVALID_HANDLE;  // failed to allocate. Pass error back.
  }

  auto [handle, pcm] = *resource;
  pcm->previousAllocation = allocationLocation ? allocationLocation : "";
  pcm->index = HALSIM_GetCANModuleIndex(busId, module);

  SimREVPHData[pcm->index].initialized = true;
  // Enable closed loop
  SimREVPHData[pcm->index].compressorConfigType =
      HAL_REVPH_COMPRESSOR_CONFIG_DIGITAL;

  return handle;
}

void HAL_FreeREVPH(HAL_REVPHHandle handle) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    pcmHandles->Free(handle);
    return;
  }
  SimREVPHData[pcm->index].initialized = false;
  pcmHandles->Free(handle);
}

HAL_Bool HAL_CheckREVPHModuleNumber(int32_t module) {
  return module >= 1 && module <= NUM_REVPH_MODULES;
}

HAL_Bool HAL_CheckREVPHSolenoidChannel(int32_t channel) {
  return channel < NUM_REVPH_CHANNELS && channel >= 0;
}

HAL_Bool HAL_GetREVPHCompressor(HAL_REVPHHandle handle, int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return false;
  }

  return SimREVPHData[pcm->index].compressorOn;
}

void HAL_SetREVPHCompressorConfig(HAL_REVPHHandle handle,
                                  const HAL_REVPHCompressorConfig* config,
                                  int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  // TODO
  // SimREVPHData[pcm->index].compressorConfigType = config.
}
void HAL_SetREVPHClosedLoopControlDisabled(HAL_REVPHHandle handle,
                                           int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  SimREVPHData[pcm->index].compressorConfigType =
      HAL_REVPH_COMPRESSOR_CONFIG_DISABLED;
}

void HAL_SetREVPHClosedLoopControlDigital(HAL_REVPHHandle handle,
                                          int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  SimREVPHData[pcm->index].compressorConfigType =
      HAL_REVPH_COMPRESSOR_CONFIG_DIGITAL;
}

void HAL_SetREVPHClosedLoopControlAnalog(HAL_REVPHHandle handle,
                                         double minAnalogVoltage,
                                         double maxAnalogVoltage,
                                         int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  SimREVPHData[pcm->index].compressorConfigType =
      HAL_REVPH_COMPRESSOR_CONFIG_ANALOG;
}

void HAL_SetREVPHClosedLoopControlHybrid(HAL_REVPHHandle handle,
                                         double minAnalogVoltage,
                                         double maxAnalogVoltage,
                                         int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  SimREVPHData[pcm->index].compressorConfigType =
      HAL_REVPH_COMPRESSOR_CONFIG_HYBRID;
}

HAL_REVPHCompressorConfigType HAL_GetREVPHCompressorConfig(
    HAL_REVPHHandle handle, int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return HAL_REVPH_COMPRESSOR_CONFIG_DISABLED;
  }
  return SimREVPHData[pcm->index].compressorConfigType;
}

HAL_Bool HAL_GetREVPHPressureSwitch(HAL_REVPHHandle handle, int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return false;
  }

  return SimREVPHData[pcm->index].pressureSwitch;
}

double HAL_GetREVPHAnalogVoltage(HAL_REVPHHandle handle, int32_t channel,
                                 int32_t* status) {
  return 0;
}

double HAL_GetREVPHCompressorCurrent(HAL_REVPHHandle handle, int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return SimREVPHData[pcm->index].compressorCurrent;
}

int32_t HAL_GetREVPHSolenoids(HAL_REVPHHandle handle, int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  std::scoped_lock lock{pcm->lock};
  auto& data = SimREVPHData[pcm->index].solenoidOutput;
  int32_t ret = 0;
  for (int i = 0; i < NUM_REVPH_CHANNELS; i++) {
    ret |= (data[i] << i);
  }
  return ret;
}
void HAL_SetREVPHSolenoids(HAL_REVPHHandle handle, int32_t mask, int32_t values,
                           int32_t* status) {
  auto pcm = pcmHandles->Get(handle);
  if (pcm == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  auto& data = SimREVPHData[pcm->index].solenoidOutput;
  wpi::util::SmallVector<decltype(data[0].SetDeferred(false)),
                         NUM_REVPH_CHANNELS>
      notifications;
  {
    std::scoped_lock lock{pcm->lock};
    for (int i = 0; i < NUM_REVPH_CHANNELS; ++i) {
      auto indexMask = (1 << i);
      if ((mask & indexMask) != 0) {
        notifications.push_back(data[i].SetDeferred((values & indexMask) != 0));
      }
    }
  }
  for (auto& notify : notifications) {
    notify();
  }
}

void HAL_FireREVPHOneShot(HAL_REVPHHandle handle, int32_t index, int32_t durMs,
                          int32_t* status) {}

double HAL_GetREVPHVoltage(HAL_REVPHHandle handle, int32_t* status) {
  return 0;
}

double HAL_GetREVPH5VVoltage(HAL_REVPHHandle handle, int32_t* status) {
  return 0;
}

double HAL_GetREVPHSolenoidCurrent(HAL_REVPHHandle handle, int32_t* status) {
  return 0;
}

double HAL_GetREVPHSolenoidVoltage(HAL_REVPHHandle handle, int32_t* status) {
  return 0;
}

void HAL_GetREVPHVersion(HAL_REVPHHandle handle, HAL_REVPHVersion* version,
                         int32_t* status) {}

void HAL_GetREVPHFaults(HAL_REVPHHandle handle, HAL_REVPHFaults* faults,
                        int32_t* status) {}

void HAL_GetREVPHStickyFaults(HAL_REVPHHandle handle,
                              HAL_REVPHStickyFaults* stickyFaults,
                              int32_t* status) {}

int32_t HAL_GetREVPHSolenoidDisabledList(HAL_REVPHHandle handle,
                                         int32_t* status) {
  return 0;
}

void HAL_ClearREVPHStickyFaults(HAL_REVPHHandle handle, int32_t* status) {}
