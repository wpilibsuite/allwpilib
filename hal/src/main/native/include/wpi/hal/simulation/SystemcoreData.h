// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>

#include "wpi/hal/CAN.h"
#include "wpi/hal/Types.h"
#include "wpi/hal/simulation/NotifyListener.h"
#include "wpi/util/string.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*HAL_SystemcoreStringCallback)(const char* name, void* param,
                                             const char* str, size_t size);

void HALSIM_ResetSystemcoreData(void);
int32_t HALSIM_RegisterSystemcoreVInVoltageCallback(HAL_NotifyCallback callback,
                                                    void* param,
                                                    HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreVInVoltageCallback(int32_t uid);
double HALSIM_GetSystemcoreVInVoltage(void);
void HALSIM_SetSystemcoreVInVoltage(double vInVoltage);
int32_t HALSIM_RegisterSystemcoreUserCurrent3V3Callback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreUserCurrent3V3Callback(int32_t uid);
double HALSIM_GetSystemcoreUserCurrent3V3(void);
void HALSIM_SetSystemcoreUserCurrent3V3(double userCurrent3V3);

int32_t HALSIM_RegisterSystemcoreUserActive3V3Callback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreUserActive3V3Callback(int32_t uid);
HAL_Bool HALSIM_GetSystemcoreUserActive3V3(void);
void HALSIM_SetSystemcoreUserActive3V3(HAL_Bool userActive3V3);

int32_t HALSIM_RegisterSystemcoreUserFaults3V3Callback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreUserFaults3V3Callback(int32_t uid);
int32_t HALSIM_GetSystemcoreUserFaults3V3(void);
void HALSIM_SetSystemcoreUserFaults3V3(int32_t userFaults3V3);

int32_t HALSIM_RegisterSystemcoreBrownoutVoltageCallback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreBrownoutVoltageCallback(int32_t uid);
double HALSIM_GetSystemcoreBrownoutVoltage(void);
void HALSIM_SetSystemcoreBrownoutVoltage(double brownoutVoltage);

int32_t HALSIM_RegisterSystemcoreBrownoutRecoveryVoltageCallback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreBrownoutRecoveryVoltageCallback(int32_t uid);
double HALSIM_GetSystemcoreBrownoutRecoveryVoltage(void);
void HALSIM_SetSystemcoreBrownoutRecoveryVoltage(
    double brownoutRecoveryVoltage);

int32_t HALSIM_RegisterSystemcoreTeamNumberCallback(HAL_NotifyCallback callback,
                                                    void* param,
                                                    HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreTeamNumberCallback(int32_t uid);
int32_t HALSIM_GetSystemcoreTeamNumber(void);
void HALSIM_SetSystemcoreTeamNumber(int32_t teamNumber);

int32_t HALSIM_RegisterSystemcoreCANBusModeCallback(int32_t busId,
                                                    HAL_NotifyCallback callback,
                                                    void* param,
                                                    HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreCANBusModeCallback(int32_t busId, int32_t uid);
HAL_CANBusMode HALSIM_GetSystemcoreCANBusMode(int32_t busId);
void HALSIM_SetSystemcoreCANBusMode(int32_t busId, HAL_CANBusMode mode);

int32_t HALSIM_RegisterSystemcoreSerialNumberCallback(
    HAL_SystemcoreStringCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreSerialNumberCallback(int32_t uid);
void HALSIM_GetSystemcoreSerialNumber(struct WPI_String* serialNumber);
void HALSIM_SetSystemcoreSerialNumber(const struct WPI_String* serialNumber);

int32_t HALSIM_RegisterSystemcoreCPUTempCallback(HAL_NotifyCallback callback,
                                                 void* param,
                                                 HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreCPUTempCallback(int32_t uid);
double HALSIM_GetSystemcoreCPUTemp(void);
void HALSIM_SetSystemcoreCPUTemp(double cpuTemp);

int32_t HALSIM_RegisterSystemcoreCPUUtilizationCallback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreCPUUtilizationCallback(int32_t uid);
double HALSIM_GetSystemcoreCPUUtilization(void);
void HALSIM_SetSystemcoreCPUUtilization(double cpuUtilization);

int32_t HALSIM_RegisterSystemcoreRAMAvailableCallback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreRAMAvailableCallback(int32_t uid);
int64_t HALSIM_GetSystemcoreRAMAvailable(void);
void HALSIM_SetSystemcoreRAMAvailable(int64_t ramAvailable);

int32_t HALSIM_RegisterSystemcoreStorageAvailableCallback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreStorageAvailableCallback(int32_t uid);
int64_t HALSIM_GetSystemcoreStorageAvailable(void);
void HALSIM_SetSystemcoreStorageAvailable(int64_t storageAvailable);

int32_t HALSIM_RegisterSystemcoreBrownoutCountCallback(
    HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify);
void HALSIM_CancelSystemcoreBrownoutCountCallback(int32_t uid);
int32_t HALSIM_GetSystemcoreBrownoutCount(void);
void HALSIM_SetSystemcoreBrownoutCount(int32_t brownoutCount);

void HALSIM_RegisterSystemcoreAllCallbacks(HAL_NotifyCallback callback,
                                           void* param, HAL_Bool initialNotify);
#ifdef __cplusplus
}  // extern "C"
#endif
