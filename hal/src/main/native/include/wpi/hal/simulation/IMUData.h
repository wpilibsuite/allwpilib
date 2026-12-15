// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/hal/Types.h"
#include "wpi/hal/simulation/NotifyListener.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t HALSIM_RegisterIMUAngleXCallback(HAL_NotifyCallback callback,
                                         void* param, HAL_Bool initialNotify);
void HALSIM_CancelIMUAngleXCallback(int32_t uid);
double HALSIM_GetIMUAngleX(void);
void HALSIM_SetIMUAngleX(double angle);

int32_t HALSIM_RegisterIMUAngleYCallback(HAL_NotifyCallback callback,
                                         void* param, HAL_Bool initialNotify);
void HALSIM_CancelIMUAngleYCallback(int32_t uid);
double HALSIM_GetIMUAngleY(void);
void HALSIM_SetIMUAngleY(double angle);

int32_t HALSIM_RegisterIMUAngleZCallback(HAL_NotifyCallback callback,
                                         void* param, HAL_Bool initialNotify);
void HALSIM_CancelIMUAngleZCallback(int32_t uid);
double HALSIM_GetIMUAngleZ(void);
void HALSIM_SetIMUAngleZ(double angle);

int32_t HALSIM_RegisterIMUGyroRateXCallback(HAL_NotifyCallback callback,
                                            void* param,
                                            HAL_Bool initialNotify);
void HALSIM_CancelIMUGyroRateXCallback(int32_t uid);
double HALSIM_GetIMUGyroRateX(void);
void HALSIM_SetIMUGyroRateX(double rate);

int32_t HALSIM_RegisterIMUGyroRateYCallback(HAL_NotifyCallback callback,
                                            void* param,
                                            HAL_Bool initialNotify);
void HALSIM_CancelIMUGyroRateYCallback(int32_t uid);
double HALSIM_GetIMUGyroRateY(void);
void HALSIM_SetIMUGyroRateY(double rate);

int32_t HALSIM_RegisterIMUGyroRateZCallback(HAL_NotifyCallback callback,
                                            void* param,
                                            HAL_Bool initialNotify);
void HALSIM_CancelIMUGyroRateZCallback(int32_t uid);
double HALSIM_GetIMUGyroRateZ(void);
void HALSIM_SetIMUGyroRateZ(double rate);

int32_t HALSIM_RegisterIMUAccelXCallback(HAL_NotifyCallback callback,
                                         void* param, HAL_Bool initialNotify);
void HALSIM_CancelIMUAccelXCallback(int32_t uid);
double HALSIM_GetIMUAccelX(void);
void HALSIM_SetIMUAccelX(double accel);

int32_t HALSIM_RegisterIMUAccelYCallback(HAL_NotifyCallback callback,
                                         void* param, HAL_Bool initialNotify);
void HALSIM_CancelIMUAccelYCallback(int32_t uid);
double HALSIM_GetIMUAccelY(void);
void HALSIM_SetIMUAccelY(double accel);

int32_t HALSIM_RegisterIMUAccelZCallback(HAL_NotifyCallback callback,
                                         void* param, HAL_Bool initialNotify);
void HALSIM_CancelIMUAccelZCallback(int32_t uid);
double HALSIM_GetIMUAccelZ(void);
void HALSIM_SetIMUAccelZ(double accel);

int32_t HALSIM_RegisterIMUYawCallback(HAL_NotifyCallback callback, void* param,
                                      HAL_Bool initialNotify);
void HALSIM_CancelIMUYawCallback(int32_t uid);
double HALSIM_GetIMUYaw(void);
void HALSIM_SetIMUYaw(double angle);

int32_t HALSIM_RegisterIMUYawTrimCallback(HAL_NotifyCallback callback,
                                          void* param, HAL_Bool initialNotify);
void HALSIM_CancelIMUYawTrimCallback(int32_t uid);
double HALSIM_GetIMUYawTrim(void);
void HALSIM_SetIMUYawTrim(double yawTrim);

#ifdef __cplusplus
}  // extern "C"
#endif
