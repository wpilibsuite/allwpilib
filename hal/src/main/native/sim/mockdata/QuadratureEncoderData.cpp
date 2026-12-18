// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "../PortsInternal.hpp"
#include "QuadratureEncoderDataInternal.hpp"

using namespace wpi::hal;

namespace wpi::hal::init {
void InitializeQuadratureEncoderData() {
  static QuadratureEncoderData sed[NUM_QUADRATURE_ENCODERS];
  ::wpi::hal::SimQuadratureEncoderData = sed;
}
}  // namespace wpi::hal::init

QuadratureEncoderData* wpi::hal::SimQuadratureEncoderData;
void QuadratureEncoderData::ResetData() {
  digitalChannelA = 0;
  digitalChannelB = 0;
  initialized.Reset(false);
  simDevice = 0;
  count.Reset(0);
  rate.Reset(0);
  reset.Reset(false);
  direction.Reset(false);
  reverseDirection.Reset(false);
  distancePerPulse.Reset(1);
}

extern "C" {
int32_t HALSIM_FindQuadratureEncoderForChannel(int32_t channel) {
  for (int i = 0; i < NUM_QUADRATURE_ENCODERS; ++i) {
    if (!SimQuadratureEncoderData[i].initialized) {
      continue;
    }
    if (SimQuadratureEncoderData[i].digitalChannelA == channel ||
        SimQuadratureEncoderData[i].digitalChannelB == channel) {
      return i;
    }
  }
  return -1;
}

void HALSIM_ResetQuadratureEncoderData(int32_t index) {
  SimQuadratureEncoderData[index].ResetData();
}

int32_t HALSIM_GetQuadratureEncoderDigitalChannelA(int32_t index) {
  return SimQuadratureEncoderData[index].digitalChannelA;
}

int32_t HALSIM_GetQuadratureEncoderDigitalChannelB(int32_t index) {
  return SimQuadratureEncoderData[index].digitalChannelB;
}

HAL_SimDeviceHandle HALSIM_GetQuadratureEncoderSimDevice(int32_t index) {
  return SimQuadratureEncoderData[index].simDevice;
}

#define DEFINE_CAPI(TYPE, CAPINAME, LOWERNAME)                            \
  HAL_SIMDATAVALUE_DEFINE_CAPI(TYPE, HALSIM, QuadratureEncoder##CAPINAME, \
                               SimQuadratureEncoderData, LOWERNAME)

DEFINE_CAPI(HAL_Bool, Initialized, initialized)
DEFINE_CAPI(double, Rate, rate)
DEFINE_CAPI(HAL_Bool, Reset, reset)
DEFINE_CAPI(HAL_Bool, Direction, direction)
DEFINE_CAPI(HAL_Bool, ReverseDirection, reverseDirection)
DEFINE_CAPI(double, DistancePerPulse, distancePerPulse)

int32_t HALSIM_RegisterQuadratureEncoderCountCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify) {
  return SimQuadratureEncoderData[index].count.RegisterCallback(callback, param,
                                                                initialNotify);
}

void HALSIM_CancelQuadratureEncoderCountCallback(int32_t index, int32_t uid) {
  SimQuadratureEncoderData[index].count.CancelCallback(uid);
}

int32_t HALSIM_GetQuadratureEncoderCount(int32_t index) {
  return SimQuadratureEncoderData[index].count;
}

void HALSIM_SetQuadratureEncoderCount(int32_t index, int32_t count) {
  SimQuadratureEncoderData[index].count = count;
  SimQuadratureEncoderData[index].reset = false;
}

void HALSIM_SetQuadratureEncoderDistance(int32_t index, double distance) {
  auto& simData = SimQuadratureEncoderData[index];
  simData.count = distance / simData.distancePerPulse;
  simData.reset = false;
}

double HALSIM_GetQuadratureEncoderDistance(int32_t index) {
  auto& simData = SimQuadratureEncoderData[index];
  return simData.count * simData.distancePerPulse;
}

#define REGISTER(NAME)                                                   \
  SimQuadratureEncoderData[index].NAME.RegisterCallback(callback, param, \
                                                        initialNotify)

void HALSIM_RegisterQuadratureEncoderAllCallbacks(int32_t index,
                                                  HAL_NotifyCallback callback,
                                                  void* param,
                                                  HAL_Bool initialNotify) {
  REGISTER(initialized);
  REGISTER(count);
  REGISTER(rate);
  REGISTER(reset);
  REGISTER(direction);
  REGISTER(reverseDirection);
  REGISTER(distancePerPulse);
}
}  // extern "C"
