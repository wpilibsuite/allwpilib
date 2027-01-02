// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "../PortsInternal.hpp"
#include "REVPHDataInternal.hpp"

using namespace wpi::hal;

namespace wpi::hal::init {
void InitializeREVPHData() {
  static REVPHData spd[NUM_REVPH_MODULES];
  ::wpi::hal::SimREVPHData = spd;
}
}  // namespace wpi::hal::init

REVPHData* wpi::hal::SimREVPHData;
void REVPHData::ResetData() {
  for (int i = 0; i < NUM_REVPH_CHANNELS; i++) {
    solenoidOutput[i].Reset(false);
  }
  initialized.Reset(false);
  compressorOn.Reset(false);
  compressorConfigType.Reset(HAL_REVPH_COMPRESSOR_CONFIG_DISABLED);
  pressureSwitch.Reset(false);
  compressorCurrent.Reset(0.0);
}

static bool IsValidModule(int32_t index) {
  return index >= 0 && index < NUM_REVPH_MODULES;
}

extern "C" {
void HALSIM_ResetREVPHData(int32_t index) {
  if (IsValidModule(index)) {
    SimREVPHData[index].ResetData();
  }
}

#define DEFINE_CAPI(TYPE, CAPINAME, LOWERNAME)                        \
  HAL_SIMDATAVALUE_DEFINE_CAPI_CHECKED(TYPE, HALSIM, REVPH##CAPINAME, \
                                       SimREVPHData, LOWERNAME,       \
                                       IsValidModule(index))

HAL_SIMDATAVALUE_DEFINE_CAPI_CHANNEL_CHECKED(
    HAL_Bool, HALSIM, REVPHSolenoidOutput, SimREVPHData, solenoidOutput,
    IsValidModule(index) && channel >= 0 && channel < NUM_REVPH_CHANNELS)
DEFINE_CAPI(HAL_Bool, Initialized, initialized)
DEFINE_CAPI(HAL_Bool, CompressorOn, compressorOn)
DEFINE_CAPI(HAL_REVPHCompressorConfigType, CompressorConfigType,
            compressorConfigType)
DEFINE_CAPI(HAL_Bool, PressureSwitch, pressureSwitch)
DEFINE_CAPI(double, CompressorCurrent, compressorCurrent)

void HALSIM_GetREVPHAllSolenoids(int32_t index, uint8_t* values) {
  if (!IsValidModule(index)) {
    *values = 0;
    return;
  }
  auto& data = SimREVPHData[index].solenoidOutput;
  uint8_t ret = 0;
  for (int i = 0; i < NUM_CTRE_SOLENOID_CHANNELS; i++) {
    ret |= (data[i] << i);
  }
  *values = ret;
}

void HALSIM_SetREVPHAllSolenoids(int32_t index, uint8_t values) {
  if (!IsValidModule(index)) {
    return;
  }
  auto& data = SimREVPHData[index].solenoidOutput;
  for (int i = 0; i < NUM_CTRE_SOLENOID_CHANNELS; i++) {
    data[i] = (values & 0x1) != 0;
    values >>= 1;
  }
}

#define REGISTER(NAME) \
  SimREVPHData[index].NAME.RegisterCallback(callback, param, initialNotify)

void HALSIM_RegisterREVPHAllNonSolenoidCallbacks(int32_t index,
                                                 HAL_NotifyCallback callback,
                                                 void* param,
                                                 HAL_Bool initialNotify) {
  if (!IsValidModule(index)) {
    return;
  }
  REGISTER(initialized);
  REGISTER(compressorOn);
  REGISTER(compressorConfigType);
  REGISTER(pressureSwitch);
  REGISTER(compressorCurrent);
}

void HALSIM_RegisterREVPHAllSolenoidCallbacks(int32_t index, int32_t channel,
                                              HAL_NotifyCallback callback,
                                              void* param,
                                              HAL_Bool initialNotify) {
  HALSIM_RegisterREVPHSolenoidOutputCallback(index, channel, callback, param,
                                             initialNotify);
}
}  // extern "C"
