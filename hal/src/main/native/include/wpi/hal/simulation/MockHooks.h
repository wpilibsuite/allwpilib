// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/hal/DriverStationTypes.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

void HALSIM_SetRuntimeType(HAL_RuntimeType type);
void HALSIM_WaitForProgramStart(HAL_Bool waitForFirstNotifier);

/**
 * Checks the startup condition used by HALSIM_WaitForProgramStart().
 *
 * @param waitForFirstNotifier also require an alarm to have been set since
 *     program start and a notifier alarm to be pending
 * @return True if the wait would complete immediately.
 */
HAL_Bool HALSIM_IsProgramStartReady(HAL_Bool waitForFirstNotifier);

void HALSIM_SetProgramStarted(HAL_Bool started);
HAL_Bool HALSIM_GetProgramStarted(void);
void HALSIM_SetProgramState(HAL_ControlWord controlWord);
void HALSIM_GetProgramState(HAL_ControlWord* controlWord);

void HALSIM_RestartTiming(void);
void HALSIM_PauseTiming(void);
void HALSIM_ResumeTiming(void);
HAL_Bool HALSIM_IsTimingPaused(void);
void HALSIM_StepTiming(int64_t delta);       // delta in nanoseconds
void HALSIM_StepTimingAsync(int64_t delta);  // delta in nanoseconds

typedef int32_t (*HALSIM_SendErrorHandler)(HAL_Bool isError, int32_t errorCode,
                                           const struct WPI_String* details,
                                           const struct WPI_String* location,
                                           const struct WPI_String* callStack,
                                           HAL_Bool printMsg);
void HALSIM_SetSendError(HALSIM_SendErrorHandler handler);

typedef int32_t (*HALSIM_SendConsoleLineHandler)(const struct WPI_String* line);
void HALSIM_SetSendConsoleLine(HALSIM_SendConsoleLineHandler handler);

typedef int32_t (*HALSIM_WriteDisplayAnsiHandler)(
    const struct WPI_String* data);
void HALSIM_SetWriteDisplayAnsi(HALSIM_WriteDisplayAnsiHandler handler);

typedef void (*HALSIM_SimPeriodicCallback)(void* param);
int32_t HALSIM_RegisterSimPeriodicBeforeCallback(
    HALSIM_SimPeriodicCallback callback, void* param);
void HALSIM_CancelSimPeriodicBeforeCallback(int32_t uid);

int32_t HALSIM_RegisterSimPeriodicAfterCallback(
    HALSIM_SimPeriodicCallback callback, void* param);
void HALSIM_CancelSimPeriodicAfterCallback(int32_t uid);

void HALSIM_CancelAllSimPeriodicCallbacks(void);

#ifdef __cplusplus
}  // extern "C"
#endif
