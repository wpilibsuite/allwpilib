// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/hal/Types.h"
#include "wpi/hal/simulation/NotifyListener.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t HALSIM_FindQuadratureEncoderForChannel(int32_t channel);

void HALSIM_ResetQuadratureEncoderData(int32_t index);
int32_t HALSIM_GetQuadratureEncoderDigitalChannelA(int32_t index);
int32_t HALSIM_GetQuadratureEncoderDigitalChannelB(int32_t index);
int32_t HALSIM_RegisterQuadratureEncoderInitializedCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify);
void HALSIM_CancelQuadratureEncoderInitializedCallback(int32_t index,
                                                       int32_t uid);
HAL_Bool HALSIM_GetQuadratureEncoderInitialized(int32_t index);
void HALSIM_SetQuadratureEncoderInitialized(int32_t index,
                                            HAL_Bool initialized);

HAL_SimDeviceHandle HALSIM_GetQuadratureEncoderSimDevice(int32_t index);

int32_t HALSIM_RegisterQuadratureEncoderCountCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify);
void HALSIM_CancelQuadratureEncoderCountCallback(int32_t index, int32_t uid);
int32_t HALSIM_GetQuadratureEncoderCount(int32_t index);
void HALSIM_SetQuadratureEncoderCount(int32_t index, int32_t count);

int32_t HALSIM_RegisterQuadratureEncoderRateCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify);
void HALSIM_CancelQuadratureEncoderRateCallback(int32_t index, int32_t uid);

int32_t HALSIM_RegisterQuadratureEncoderResetCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify);
void HALSIM_CancelQuadratureEncoderResetCallback(int32_t index, int32_t uid);
HAL_Bool HALSIM_GetQuadratureEncoderReset(int32_t index);
void HALSIM_SetQuadratureEncoderReset(int32_t index, HAL_Bool reset);

int32_t HALSIM_RegisterQuadratureEncoderDirectionCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify);
void HALSIM_CancelQuadratureEncoderDirectionCallback(int32_t index,
                                                     int32_t uid);
HAL_Bool HALSIM_GetQuadratureEncoderDirection(int32_t index);
void HALSIM_SetQuadratureEncoderDirection(int32_t index, HAL_Bool direction);

int32_t HALSIM_RegisterQuadratureEncoderReverseDirectionCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify);
void HALSIM_CancelQuadratureEncoderReverseDirectionCallback(int32_t index,
                                                            int32_t uid);
HAL_Bool HALSIM_GetQuadratureEncoderReverseDirection(int32_t index);
void HALSIM_SetQuadratureEncoderReverseDirection(int32_t index,
                                                 HAL_Bool reverseDirection);

int32_t HALSIM_RegisterQuadratureEncoderDistancePerPulseCallback(
    int32_t index, HAL_NotifyCallback callback, void* param,
    HAL_Bool initialNotify);
void HALSIM_CancelQuadratureEncoderDistancePerPulseCallback(int32_t index,
                                                            int32_t uid);
double HALSIM_GetQuadratureEncoderDistancePerPulse(int32_t index);
void HALSIM_SetQuadratureEncoderDistancePerPulse(int32_t index,
                                                 double distancePerPulse);

void HALSIM_RegisterQuadratureEncoderAllCallbacks(int32_t index,
                                                  HAL_NotifyCallback callback,
                                                  void* param,
                                                  HAL_Bool initialNotify);

void HALSIM_SetQuadratureEncoderDistance(int32_t index, double distance);
double HALSIM_GetQuadratureEncoderDistance(int32_t index);
void HALSIM_SetQuadratureEncoderRate(int32_t index, double rate);
double HALSIM_GetQuadratureEncoderRate(int32_t index);

#ifdef __cplusplus
}  // extern "C"
#endif
