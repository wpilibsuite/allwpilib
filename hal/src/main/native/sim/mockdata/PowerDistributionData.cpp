// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <algorithm>

#include "../PortsInternal.hpp"
#include "PowerDistributionDataInternal.hpp"

using namespace wpi::hal;

namespace wpi::hal::init {
void InitializePowerDistributionData() {
  static PowerDistributionData spd[NUM_PD_SIM_MODULES];
  ::wpi::hal::SimPowerDistributionData = spd;
}
}  // namespace wpi::hal::init

PowerDistributionData* wpi::hal::SimPowerDistributionData;
void PowerDistributionData::ResetData() {
  initialized.Reset(false);
  temperature.Reset(0.0);
  voltage.Reset(12.0);
  for (int i = 0; i < NUM_PD_SIM_CHANNELS; i++) {
    current[i].Reset(0.0);
  }
}

static bool IsValidModule(int32_t index) {
  return index >= 0 && index < NUM_PD_SIM_MODULES;
}

extern "C" {
void HALSIM_ResetPowerDistributionData(int32_t index) {
  if (IsValidModule(index)) {
    SimPowerDistributionData[index].ResetData();
  }
}

#define DEFINE_CAPI(TYPE, CAPINAME, LOWERNAME)                             \
  HAL_SIMDATAVALUE_DEFINE_CAPI_CHECKED(                                    \
      TYPE, HALSIM, PowerDistribution##CAPINAME, SimPowerDistributionData, \
      LOWERNAME, IsValidModule(index))

DEFINE_CAPI(HAL_Bool, Initialized, initialized)
DEFINE_CAPI(double, Temperature, temperature)
DEFINE_CAPI(double, Voltage, voltage)
HAL_SIMDATAVALUE_DEFINE_CAPI_CHANNEL_CHECKED(
    double, HALSIM, PowerDistributionCurrent, SimPowerDistributionData, current,
    IsValidModule(index) && channel >= 0 && channel < NUM_PD_SIM_CHANNELS)

void HALSIM_GetPowerDistributionAllCurrents(int32_t index, double* currents,
                                            int length) {
  int toCopy = (std::min)(length, NUM_PD_SIM_CHANNELS);
  if (!IsValidModule(index)) {
    std::fill_n(currents, toCopy, 0.0);
    return;
  }
  auto& data = SimPowerDistributionData[index].current;
  for (int i = 0; i < toCopy; i++) {
    currents[i] = data[i];
  }
}

void HALSIM_SetPowerDistributionAllCurrents(int32_t index,
                                            const double* currents,
                                            int length) {
  if (!IsValidModule(index)) {
    return;
  }
  auto& data = SimPowerDistributionData[index].current;
  int toCopy = (std::min)(length, NUM_PD_SIM_CHANNELS);
  for (int i = 0; i < toCopy; i++) {
    data[i] = currents[i];
  }
}

#define REGISTER(NAME)                                                   \
  SimPowerDistributionData[index].NAME.RegisterCallback(callback, param, \
                                                        initialNotify)

void HALSIM_RegisterPowerDistributionAllNonCurrentCallbacks(
    int32_t index, int32_t channel, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify) {
  if (!IsValidModule(index)) {
    return;
  }
  REGISTER(initialized);
  REGISTER(temperature);
  REGISTER(voltage);
}
}  // extern "C"
