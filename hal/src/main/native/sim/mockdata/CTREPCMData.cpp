// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "../PortsInternal.hpp"
#include "CTREPCMDataInternal.hpp"

using namespace wpi::hal;

namespace wpi::hal::init {
void InitializeCTREPCMData() {
  static CTREPCMData spd[NUM_CTREPCM_MODULES];
  ::wpi::hal::SimCTREPCMData = spd;
}
}  // namespace wpi::hal::init

CTREPCMData* wpi::hal::SimCTREPCMData;
void CTREPCMData::ResetData() {
  for (int i = 0; i < NUM_CTRE_SOLENOID_CHANNELS; i++) {
    solenoidOutput[i].Reset(false);
  }
  initialized.Reset(false);
  compressorOn.Reset(false);
  closedLoopEnabled.Reset(true);
  pressureSwitch.Reset(false);
  compressorCurrent.Reset(0.0);
}

static bool IsValidModule(int32_t index) {
  return index >= 0 && index < NUM_CTREPCM_MODULES;
}

extern "C" {
void HALSIM_ResetCTREPCMData(int32_t index) {
  if (IsValidModule(index)) {
    SimCTREPCMData[index].ResetData();
  }
}

#define DEFINE_CAPI(TYPE, CAPINAME, LOWERNAME)                          \
  HAL_SIMDATAVALUE_DEFINE_CAPI_CHECKED(TYPE, HALSIM, CTREPCM##CAPINAME, \
                                       SimCTREPCMData, LOWERNAME,       \
                                       IsValidModule(index))

HAL_SIMDATAVALUE_DEFINE_CAPI_CHANNEL_CHECKED(
    HAL_Bool, HALSIM, CTREPCMSolenoidOutput, SimCTREPCMData, solenoidOutput,
    IsValidModule(index) && channel >= 0 &&
        channel < NUM_CTRE_SOLENOID_CHANNELS)
DEFINE_CAPI(HAL_Bool, Initialized, initialized)
DEFINE_CAPI(HAL_Bool, CompressorOn, compressorOn)
DEFINE_CAPI(HAL_Bool, ClosedLoopEnabled, closedLoopEnabled)
DEFINE_CAPI(HAL_Bool, PressureSwitch, pressureSwitch)
DEFINE_CAPI(double, CompressorCurrent, compressorCurrent)

void HALSIM_GetCTREPCMAllSolenoids(int32_t index, uint8_t* values) {
  if (!IsValidModule(index)) {
    *values = 0;
    return;
  }
  auto& data = SimCTREPCMData[index].solenoidOutput;
  uint8_t ret = 0;
  for (int i = 0; i < NUM_CTRE_SOLENOID_CHANNELS; i++) {
    ret |= (data[i] << i);
  }
  *values = ret;
}

void HALSIM_SetCTREPCMAllSolenoids(int32_t index, uint8_t values) {
  if (!IsValidModule(index)) {
    return;
  }
  auto& data = SimCTREPCMData[index].solenoidOutput;
  for (int i = 0; i < NUM_CTRE_SOLENOID_CHANNELS; i++) {
    data[i] = (values & 0x1) != 0;
    values >>= 1;
  }
}

#define REGISTER(NAME) \
  SimCTREPCMData[index].NAME.RegisterCallback(callback, param, initialNotify)

void HALSIM_RegisterCTREPCMAllNonSolenoidCallbacks(int32_t index,
                                                   HAL_NotifyCallback callback,
                                                   void* param,
                                                   HAL_Bool initialNotify) {
  if (!IsValidModule(index)) {
    return;
  }
  REGISTER(initialized);
  REGISTER(compressorOn);
  REGISTER(closedLoopEnabled);
  REGISTER(pressureSwitch);
  REGISTER(compressorCurrent);
}

void HALSIM_RegisterCTREPCMAllSolenoidCallbacks(int32_t index, int32_t channel,
                                                HAL_NotifyCallback callback,
                                                void* param,
                                                HAL_Bool initialNotify) {
  HALSIM_RegisterCTREPCMSolenoidOutputCallback(index, channel, callback, param,
                                               initialNotify);
}
}  // extern "C"
