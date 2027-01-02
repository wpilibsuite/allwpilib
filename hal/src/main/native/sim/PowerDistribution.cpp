// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/PowerDistribution.h"

#include <algorithm>
#include <mutex>
#include <span>

#include "HALInitializer.hpp"
#include "PortsInternal.hpp"
#include "mockdata/PowerDistributionDataInternal.hpp"
#include "wpi/hal/CANAPI.h"
#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/can/CANStatus.hpp"
#include "wpi/hal/can/CTREPDPFrames.hpp"
#include "wpi/hal/can/REVPDHFrames.hpp"
#include "wpi/hal/handles/HandlesInternal.hpp"
#include "wpi/util/SmallVector.hpp"

#if __has_include("../CANAPIInternal.hpp")
#include "../CANAPIInternal.hpp"
#else
#include "../cpp/CANAPIInternal.hpp"
#endif

using namespace wpi::hal;

namespace {
struct ModuleInfo {
  HAL_PowerDistributionType type;
  HAL_CANManufacturer manufacturer;
  int32_t defaultModule;
  int32_t modules;
  int32_t channels;
  const char* name;
  std::span<const can::StatusFrame> statusFrames;
};

constexpr ModuleInfo kModules[] = {
    {HAL_POWER_DISTRIBUTION_CTRE, HAL_CAN_MAN_CTRE, 0, NUM_CTREPDP_MODULES,
     NUM_CTREPDP_CHANNELS, "CTRE PDP", can::ctrepdp::StatusFrames},
    {HAL_POWER_DISTRIBUTION_REV, HAL_CAN_MAN_REV, 1, NUM_REVPDH_MODULES,
     NUM_REVPDH_CHANNELS, "REV PDH", can::revpdh::StatusFrames},
};

constexpr ModuleInfo GetModuleInfo(HAL_PowerDistributionType type) {
  for (const auto& info : kModules) {
    if (info.type == type) {
      return info;
    }
  }
  return {};
}

constexpr ModuleInfo GetModuleInfo(HAL_CANManufacturer manufacturer) {
  for (const auto& info : kModules) {
    if (info.manufacturer == manufacturer) {
      return info;
    }
  }
  return {};
}

// Global resets close CAN handles without calling HAL_CleanPowerDistribution.
// Track the actual handles so a reset can't discard a newly opened owner.
struct PowerDistributionHandles final : HandleBase {
  // Protected by the corresponding initialized value's lock.
  wpi::util::SmallVector<HAL_CANHandle, 1> owners[NUM_PD_SIM_MODULES];

  can::CANDeviceInfo GetDevice(HAL_PowerDistributionHandle handle,
                               int32_t* status) const {
    auto device = can::GetCANDeviceInfo(handle, status);
    if (*status != 0) {
      return {};
    }
    // Generic CAN handles can have ID 63 or share an ID with an open board.
    int32_t module = device.deviceId;
    if (module < 0 || module >= NUM_PD_SIM_MODULES) {
      *status = HAL_HANDLE_ERROR;
      return {};
    }
    std::scoped_lock lock{
        SimPowerDistributionData[module].initialized.GetMutex()};
    const auto& handles = owners[module];
    if (std::ranges::find(handles, handle) == handles.end()) {
      *status = HAL_HANDLE_ERROR;
      return {};
    }
    return device;
  }

  void RemoveClosed(int32_t module) {
    auto& initialized = SimPowerDistributionData[module].initialized;
    std::unique_lock lock{initialized.GetMutex()};
    auto& handles = owners[module];
    auto removed = wpi::util::erase_if(
        handles, [](HAL_CANHandle handle) { return !can::IsOpen(handle); });
    if (removed && handles.empty()) {
      auto notify = initialized.SetDeferred(false);
      lock.unlock();
      notify();
    }
  }

  void ResetHandles() override {
    for (int32_t i = 0; i < NUM_PD_SIM_MODULES; ++i) {
      RemoveClosed(i);
    }
  }
};
PowerDistributionHandles* pdHandles;
}  // namespace

namespace wpi::hal::init {
void InitializePowerDistribution() {
  static PowerDistributionHandles handles;
  pdHandles = &handles;
}
}  // namespace wpi::hal::init

extern "C" {
HAL_PowerDistributionHandle HAL_InitializePowerDistribution(
    int32_t busId, int32_t module, HAL_PowerDistributionType type,
    const char* allocationLocation, int32_t* status) {
  if (type == HAL_POWER_DISTRIBUTION_AUTOMATIC) {
    if (module != HAL_DEFAULT_POWER_DISTRIBUTION_MODULE) {
      *status =
          MakeError(HAL_PARAMETER_OUT_OF_RANGE,
                    "Automatic PowerDistributionType must have default module");
      return HAL_INVALID_HANDLE;
    }

    type = HAL_POWER_DISTRIBUTION_CTRE;
  }

  auto info = GetModuleInfo(type);
  if (info.modules == 0) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return HAL_INVALID_HANDLE;
  }
  if (module == HAL_DEFAULT_POWER_DISTRIBUTION_MODULE) {
    module = info.defaultModule;
  }
  if (module < 0 || module >= info.modules) {
    *status = MakeErrorIndexOutOfRange(HAL_RESOURCE_OUT_OF_RANGE, info.name, 0,
                                       info.modules - 1, module);
    return HAL_INVALID_HANDLE;
  }
  wpi::hal::init::CheckInit();
  auto& initialized = SimPowerDistributionData[module].initialized;
  std::unique_lock lock{initialized.GetMutex()};
  auto handle = HAL_InitializeCAN(busId, info.manufacturer, module,
                                  HAL_CAN_DEV_POWER_DISTRIBUTION, status);
  if (*status != 0) {
    return HAL_INVALID_HANDLE;
  }

  pdHandles->owners[module].push_back(handle);
  auto notify = initialized.SetDeferred(true);
  lock.unlock();
  notify();
  return handle;
}

HAL_Bool HAL_IsPowerDistributionConnected(HAL_PowerDistributionHandle handle,
                                          int32_t* status) {
  *status = 0;
  auto device = pdHandles->GetDevice(handle, status);
  if (*status != 0) {
    return false;
  }
  return can::HasFreshStatus(
      handle, GetModuleInfo(device.manufacturer).statusFrames, status);
}

int32_t HAL_GetPowerDistributionModuleNumber(HAL_PowerDistributionHandle handle,
                                             int32_t* status) {
  return pdHandles->GetDevice(handle, status).deviceId;
}

HAL_Bool HAL_CheckPowerDistributionModule(int32_t module,
                                          HAL_PowerDistributionType type) {
  return module >= 0 && module < GetModuleInfo(type).modules;
}

HAL_Bool HAL_CheckPowerDistributionChannel(HAL_PowerDistributionHandle handle,
                                           int32_t channel) {
  int32_t status = 0;
  return channel >= 0 &&
         channel < HAL_GetPowerDistributionNumChannels(handle, &status);
}

HAL_PowerDistributionType HAL_GetPowerDistributionType(
    HAL_PowerDistributionHandle handle, int32_t* status) {
  auto device = pdHandles->GetDevice(handle, status);
  return GetModuleInfo(device.manufacturer).type;
}

int32_t HAL_GetPowerDistributionNumChannels(HAL_PowerDistributionHandle handle,
                                            int32_t* status) {
  auto device = pdHandles->GetDevice(handle, status);
  return GetModuleInfo(device.manufacturer).channels;
}

void HAL_CleanPowerDistribution(HAL_PowerDistributionHandle handle) {
  int32_t status = 0;
  auto module = HAL_GetPowerDistributionModuleNumber(handle, &status);
  if (status == 0) {
    HAL_CleanCAN(handle);
    pdHandles->RemoveClosed(module);
  }
}

double HAL_GetPowerDistributionTemperature(HAL_PowerDistributionHandle handle,
                                           int32_t* status) {
  auto module = HAL_GetPowerDistributionModuleNumber(handle, status);
  if (*status != 0) {
    return 0.0;
  }
  return SimPowerDistributionData[module].temperature;
}
double HAL_GetPowerDistributionVoltage(HAL_PowerDistributionHandle handle,
                                       int32_t* status) {
  auto module = HAL_GetPowerDistributionModuleNumber(handle, status);
  if (*status != 0) {
    return 0.0;
  }
  return SimPowerDistributionData[module].voltage;
}
double HAL_GetPowerDistributionChannelCurrent(
    HAL_PowerDistributionHandle handle, int32_t channel, int32_t* status) {
  auto [module, manufacturer] = pdHandles->GetDevice(handle, status);
  if (*status != 0) {
    return 0.0;
  }
  auto& data = SimPowerDistributionData[module];
  if (channel < 0 || channel >= GetModuleInfo(manufacturer).channels) {
    *status = manufacturer == HAL_CAN_MAN_REV ? HAL_RESOURCE_OUT_OF_RANGE
                                              : HAL_PARAMETER_OUT_OF_RANGE;
    return 0.0;
  }
  return data.current[channel];
}
void HAL_GetPowerDistributionAllChannelCurrents(
    HAL_PowerDistributionHandle handle, double* currents,
    int32_t currentsLength, int32_t* status) {
  auto [module, manufacturer] = pdHandles->GetDevice(handle, status);
  if (*status != 0) {
    return;
  }

  auto& data = SimPowerDistributionData[module];
  int toCopy = (std::min)(currentsLength, GetModuleInfo(manufacturer).channels);
  for (int i = 0; i < toCopy; i++) {
    currents[i] = data.current[i];
  }
}
double HAL_GetPowerDistributionTotalCurrent(HAL_PowerDistributionHandle handle,
                                            int32_t* status) {
  auto [module, manufacturer] = pdHandles->GetDevice(handle, status);
  if (*status != 0) {
    return 0.0;
  }

  double total = 0.0;
  auto& data = SimPowerDistributionData[module];
  int channels = GetModuleInfo(manufacturer).channels;
  for (int i = 0; i < channels; i++) {
    total += data.current[i];
  }
  return total;
}
double HAL_GetPowerDistributionTotalPower(HAL_PowerDistributionHandle handle,
                                          int32_t* status) {
  double voltage = HAL_GetPowerDistributionVoltage(handle, status);
  double current = HAL_GetPowerDistributionTotalCurrent(handle, status);
  return voltage * current;
}
double HAL_GetPowerDistributionTotalEnergy(HAL_PowerDistributionHandle handle,
                                           int32_t* status) {
  return 0.0;
}
void HAL_ResetPowerDistributionTotalEnergy(HAL_PowerDistributionHandle handle,
                                           int32_t* status) {}
void HAL_ClearPowerDistributionStickyFaults(HAL_PowerDistributionHandle handle,
                                            int32_t* status) {}
void HAL_SetPowerDistributionSwitchableChannel(
    HAL_PowerDistributionHandle handle, HAL_Bool state, int32_t* status) {}

HAL_Bool HAL_GetPowerDistributionSwitchableChannel(
    HAL_PowerDistributionHandle handle, int32_t* status) {
  return false;
}

void HAL_GetPowerDistributionVersion(HAL_PowerDistributionHandle handle,
                                     HAL_PowerDistributionVersion* version,
                                     int32_t* status) {}

void HAL_GetPowerDistributionFaults(HAL_PowerDistributionHandle handle,
                                    HAL_PowerDistributionFaults* faults,
                                    int32_t* status) {}

void HAL_GetPowerDistributionStickyFaults(
    HAL_PowerDistributionHandle handle,
    HAL_PowerDistributionStickyFaults* stickyFaults, int32_t* status) {}
}  // extern "C"
