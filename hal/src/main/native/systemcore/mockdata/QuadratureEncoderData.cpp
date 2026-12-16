// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/simulation/QuadratureEncoderData.h"

#include "wpi/hal/simulation/SimDataValue.hpp"

extern "C" {
int32_t HALSIM_FindQuadratureEncoderForChannel(int32_t channel) {
  return 0;
}

void HALSIM_ResetQuadratureEncoderData(int32_t index) {}

int32_t HALSIM_GetQuadratureEncoderDigitalChannelA(int32_t index) {
  return 0;
}

int32_t HALSIM_GetQuadratureEncoderDigitalChannelB(int32_t index) {
  return 0;
}

HAL_SimDeviceHandle HALSIM_GetQuadratureEncoderSimDevice(int32_t index) {
  return 0;
}

#define DEFINE_CAPI(TYPE, CAPINAME, RETURN) \
  HAL_SIMDATAVALUE_STUB_CAPI(TYPE, HALSIM, QuadratureEncoder##CAPINAME, RETURN)

DEFINE_CAPI(HAL_Bool, Initialized, false)
DEFINE_CAPI(int32_t, Count, 0)
DEFINE_CAPI(double, Rate, 0)
DEFINE_CAPI(HAL_Bool, Reset, false)
DEFINE_CAPI(HAL_Bool, Direction, false)
DEFINE_CAPI(HAL_Bool, ReverseDirection, false)
DEFINE_CAPI(double, DistancePerPulse, 0)

void HALSIM_SetQuadratureEncoderDistance(int32_t index, double distance) {}

double HALSIM_GetQuadratureEncoderDistance(int32_t index) {
  return 0;
}

void HALSIM_RegisterQuadratureEncoderAllCallbacks(int32_t index,
                                                  HAL_NotifyCallback callback,
                                                  void* param,
                                                  HAL_Bool initialNotify) {}
}  // extern "C"
