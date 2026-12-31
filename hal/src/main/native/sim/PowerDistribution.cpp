// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/PowerDistribution.h"

#include <memory>

#include "HALInitializer.hpp"
#include "PortsInternal.hpp"
#include "mockdata/PowerDistributionDataInternal.hpp"
#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/can/CANStatus.hpp"
#include "wpi/hal/can/CTREPDPFrames.hpp"
#include "wpi/hal/can/REVPDHFrames.hpp"
#include "wpi/hal/handles/UnlimitedHandleResource.hpp"

using namespace wpi::hal;

namespace {
struct PowerDistribution {
  HAL_CANHandle canHandle;
  int32_t module;
};

using PDPHandles =
    UnlimitedHandleResource<HAL_PowerDistributionHandle, PowerDistribution,
                            HAL_HandleEnum::CTRE_PDP>;
using PDHHandles =
    UnlimitedHandleResource<HAL_PowerDistributionHandle, PowerDistribution,
                            HAL_HandleEnum::REV_PDH>;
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
    module = 0;
  }

  if (!HAL_CheckPowerDistributionModule(module, type)) {
    if (type == HAL_PowerDistributionType::HAL_POWER_DISTRIBUTION_CTRE) {
      *status = MakeErrorIndexOutOfRange(HAL_RESOURCE_OUT_OF_RANGE,
                                         "Invalid Index for CTRE PDP", 0,
                                         NUM_CTREPDP_MODULES - 1, module);
    } else {
      *status = MakeErrorIndexOutOfRange(HAL_RESOURCE_OUT_OF_RANGE,
                                         "Invalid Index for REV PDH", 1,
                                         NUM_REVPDH_MODULES, module);
    }
    return HAL_INVALID_HANDLE;
  }
  wpi::hal::init::CheckInit();
  bool ctre = type == HAL_POWER_DISTRIBUTION_CTRE;
  auto device = std::make_shared<PowerDistribution>();
  device->module = module;
  device->canHandle =
      HAL_InitializeCAN(busId, ctre ? HAL_CAN_MAN_CTRE : HAL_CAN_MAN_REV,
                        module, HAL_CAN_DEV_POWER_DISTRIBUTION, status);
  if (*status != 0) {
    return HAL_INVALID_HANDLE;
  }
  auto handle =
      ctre ? pdpHandles->Allocate(device) : pdhHandles->Allocate(device);
  if (handle == HAL_INVALID_HANDLE) {
    HAL_CleanCAN(device->canHandle);
    *status = HAL_NO_AVAILABLE_RESOURCES;
    return HAL_INVALID_HANDLE;
  }
  SimPowerDistributionData[module].initialized = true;
  return handle;
}

HAL_Bool HAL_IsPowerDistributionConnected(HAL_PowerDistributionHandle handle,
                                          int32_t* status) {
  auto device = GetModule(handle, status);
  if (!device) {
    return false;
  }
  if (IsCtre(handle)) {
    return can::HasFreshStatus(device->canHandle, can::ctrepdp::StatusFrames,
                               status);
  }
  return can::HasFreshStatus(device->canHandle, can::revpdh::StatusFrames,
                             status);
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
  auto device =
      IsCtre(handle) ? pdpHandles->Free(handle) : pdhHandles->Free(handle);
  if (device) {
    HAL_CleanCAN(device->canHandle);
    SimPowerDistributionData[device->module].initialized = false;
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
  auto module = HAL_GetPowerDistributionModuleNumber(handle, status);
  if (*status != 0) {
    return 0.0;
  }
  return SimPowerDistributionData[module].current[channel];
}
void HAL_GetPowerDistributionAllChannelCurrents(
    HAL_PowerDistributionHandle handle, double* currents,
    int32_t currentsLength, int32_t* status) {
  auto module = HAL_GetPowerDistributionModuleNumber(handle, status);
  if (*status != 0) {
    return;
  }

  auto& data = SimPowerDistributionData[module];
  int toCopy = (std::min)(currentsLength,
                          HAL_GetPowerDistributionNumChannels(handle, status));
  for (int i = 0; i < toCopy; i++) {
    currents[i] = data.current[i];
  }
}
double HAL_GetPowerDistributionTotalCurrent(HAL_PowerDistributionHandle handle,
                                            int32_t* status) {
  auto module = HAL_GetPowerDistributionModuleNumber(handle, status);
  if (*status != 0) {
    return 0.0;
  }

  double total = 0.0;
  auto& data = SimPowerDistributionData[module];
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
