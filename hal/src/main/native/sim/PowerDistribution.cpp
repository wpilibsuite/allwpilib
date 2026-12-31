// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/PowerDistribution.h"

#include <memory>
#include <string>

#include "HALInitializer.hpp"
#include "PortsInternal.hpp"
#include "mockdata/PowerDistributionDataInternal.hpp"
#include "wpi/hal/CANAPI.h"
#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/CANHandleResource.hpp"
#include "wpi/hal/simulation/CanData.h"

using namespace wpi::hal;

namespace {
struct PowerDistribution {
  HAL_CANHandle canHandle;
  int32_t module;
  int32_t index;
  std::string previousAllocation;
};

using PDPHandles =
    CANHandleResource<HAL_PowerDistributionHandle, PowerDistribution,
                      NUM_CAN_BUSES, NUM_CTREPDP_MODULES,
                      HAL_HandleEnum::CTRE_PDP>;
using PDHHandles =
    CANHandleResource<HAL_PowerDistributionHandle, PowerDistribution,
                      NUM_CAN_BUSES, NUM_REVPDH_MODULES,
                      HAL_HandleEnum::REV_PDH, 1>;
PDPHandles* pdpHandles;
PDHHandles* pdhHandles;
}  // namespace

namespace wpi::hal::init {
void InitializePowerDistribution() {
  static PDPHandles pdp;
  static PDHHandles pdh;
  pdpHandles = &pdp;
  pdhHandles = &pdh;
}
}  // namespace wpi::hal::init

static bool IsCtre(HAL_PowerDistributionHandle handle) {
  return isHandleType(handle, HAL_HandleEnum::CTRE_PDP);
}

static std::shared_ptr<PowerDistribution> GetModule(
    HAL_PowerDistributionHandle handle, int32_t* status) {
  auto device =
      IsCtre(handle) ? pdpHandles->Get(handle) : pdhHandles->Get(handle);
  if (!device) {
    *status = HAL_HANDLE_ERROR;
  }
  return device;
}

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

  wpi::hal::init::CheckInit();
  bool ctre = type == HAL_POWER_DISTRIBUTION_CTRE;
  if (module == HAL_DEFAULT_POWER_DISTRIBUTION_MODULE) {
    module = ctre ? 0 : 1;
  }
  auto resource = ctre ? pdpHandles->Allocate(busId, module, "CTRE PDP")
                       : pdhHandles->Allocate(busId, module, "REV PDH");
  if (!resource) {
    *status = resource.error();
    return HAL_INVALID_HANDLE;
  }
  auto [handle, device] = *resource;
  device->canHandle =
      HAL_InitializeCAN(busId, ctre ? HAL_CAN_MAN_CTRE : HAL_CAN_MAN_REV,
                        module, HAL_CAN_DEV_POWER_DISTRIBUTION, status);
  if (*status != 0) {
    if (ctre) {
      pdpHandles->Free(handle);
    } else {
      pdhHandles->Free(handle);
    }
    return HAL_INVALID_HANDLE;
  }
  device->previousAllocation = allocationLocation ? allocationLocation : "";
  device->module = module;
  device->index = HALSIM_GetCANModuleIndex(busId, module);
  SimPowerDistributionData[device->index].initialized = true;
  return handle;
}

int32_t HAL_GetPowerDistributionModuleNumber(HAL_PowerDistributionHandle handle,
                                             int32_t* status) {
  auto device = GetModule(handle, status);
  return device ? device->module : 0;
}

HAL_Bool HAL_CheckPowerDistributionModule(int32_t module,
                                          HAL_PowerDistributionType type) {
  if (type == HAL_PowerDistributionType::HAL_POWER_DISTRIBUTION_CTRE) {
    return module < NUM_CTREPDP_MODULES && module >= 0;
  } else {
    return module <= NUM_REVPDH_MODULES && module >= 1;
  }
}

HAL_Bool HAL_CheckPowerDistributionChannel(HAL_PowerDistributionHandle handle,
                                           int32_t channel) {
  if (IsCtre(handle)) {
    return channel < NUM_CTREPDP_CHANNELS && channel >= 0;
  } else {
    return channel < NUM_REVPDH_CHANNELS && channel >= 0;
  }
}

HAL_PowerDistributionType HAL_GetPowerDistributionType(
    HAL_PowerDistributionHandle handle, int32_t* status) {
  return IsCtre(handle) ? HAL_POWER_DISTRIBUTION_CTRE
                        : HAL_POWER_DISTRIBUTION_REV;
}

int32_t HAL_GetPowerDistributionNumChannels(HAL_PowerDistributionHandle handle,
                                            int32_t* status) {
  if (IsCtre(handle)) {
    return NUM_CTREPDP_CHANNELS;
  } else {
    return NUM_REVPDH_CHANNELS;
  }
}

void HAL_CleanPowerDistribution(HAL_PowerDistributionHandle handle) {
  int32_t status = 0;
  if (auto device = GetModule(handle, &status)) {
    HAL_CleanCAN(device->canHandle);
    SimPowerDistributionData[device->index].initialized = false;
    if (IsCtre(handle)) {
      pdpHandles->Free(handle);
    } else {
      pdhHandles->Free(handle);
    }
  }
}

double HAL_GetPowerDistributionTemperature(HAL_PowerDistributionHandle handle,
                                           int32_t* status) {
  auto device = GetModule(handle, status);
  if (!device) {
    return 0.0;
  }
  return SimPowerDistributionData[device->index].temperature;
}
double HAL_GetPowerDistributionVoltage(HAL_PowerDistributionHandle handle,
                                       int32_t* status) {
  auto device = GetModule(handle, status);
  if (!device) {
    return 0.0;
  }
  return SimPowerDistributionData[device->index].voltage;
}
double HAL_GetPowerDistributionChannelCurrent(
    HAL_PowerDistributionHandle handle, int32_t channel, int32_t* status) {
  auto device = GetModule(handle, status);
  if (!device) {
    return 0.0;
  }
  return SimPowerDistributionData[device->index].current[channel];
}
void HAL_GetPowerDistributionAllChannelCurrents(
    HAL_PowerDistributionHandle handle, double* currents,
    int32_t currentsLength, int32_t* status) {
  auto device = GetModule(handle, status);
  if (!device) {
    return;
  }

  auto& data = SimPowerDistributionData[device->index];
  int toCopy = (std::min)(currentsLength,
                          HAL_GetPowerDistributionNumChannels(handle, status));
  for (int i = 0; i < toCopy; i++) {
    currents[i] = data.current[i];
  }
}
double HAL_GetPowerDistributionTotalCurrent(HAL_PowerDistributionHandle handle,
                                            int32_t* status) {
  auto device = GetModule(handle, status);
  if (!device) {
    return 0.0;
  }

  double total = 0.0;
  auto& data = SimPowerDistributionData[device->index];
  int channels = HAL_GetPowerDistributionNumChannels(handle, status);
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
