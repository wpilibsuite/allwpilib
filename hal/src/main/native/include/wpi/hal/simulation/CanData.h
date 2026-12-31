// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/hal/Ports.h"
#include "wpi/hal/Types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * CAN send and receive callbacks run synchronously on the calling thread.
 * Multiple threads can invoke the same callback concurrently. Synchronize
 * access to shared state and cancel the registration before freeing param.
 * A callback that cancels itself must keep param alive until it returns.
 */
typedef void (*HAL_CAN_SendMessageCallback)(
    const char* name, void* param, int32_t busId, uint32_t messageId,
    const struct HAL_CANMessage* message, int32_t periodMs, int32_t* status);

typedef void (*HAL_CAN_ReceiveMessageCallback)(
    const char* name, void* param, int32_t busId, uint32_t messageId,
    struct HAL_CANReceiveMessage* message, int32_t* status);

typedef void (*HAL_CAN_OpenStreamSessionCallback)(
    const char* name, void* param, HAL_CANStreamHandle* streamHandle,
    int32_t busId, uint32_t messageId, uint32_t messageIDMask,
    uint32_t maxMessages, int32_t* status);

typedef void (*HAL_CAN_CloseStreamSessionCallback)(
    const char* name, void* param, HAL_CANStreamHandle sessionHandle);

typedef void (*HAL_CAN_ReadStreamSessionCallback)(
    const char* name, void* param, HAL_CANStreamHandle sessionHandle,
    struct HAL_CANStreamMessage* messages, uint32_t messagesToRead,
    uint32_t* messagesRead, int32_t* status);

typedef void (*HAL_CAN_GetCANStatusCallback)(
    const char* name, void* param, int32_t busId, float* percentBusUtilization,
    uint32_t* busOffCount, uint32_t* txFullCount, uint32_t* receiveErrorCount,
    uint32_t* transmitErrorCount, int32_t* status);

/**
 * Gets the simulation data index for a CAN module. Each bus has a separate
 * slot for every six-bit CAN ID. Bus zero retains the original module indices.
 *
 * @param busId CAN bus ID
 * @param module CAN device ID (0-63)
 * @return the simulation index, or -1 for an invalid bus or module
 */
static inline int32_t HALSIM_GetCANModuleIndex(int32_t busId, int32_t module) {
  if (busId < 0 || busId >= HAL_GetNumCanBuses() || module < 0 ||
      module >= 64) {
    return -1;
  }
  return busId * 64 + module;
}

void HALSIM_ResetCanData(void);

int32_t HALSIM_RegisterCanSendMessageCallback(
    HAL_CAN_SendMessageCallback callback, void* param);
void HALSIM_CancelCanSendMessageCallback(int32_t uid);

int32_t HALSIM_RegisterCanReceiveMessageCallback(
    HAL_CAN_ReceiveMessageCallback callback, void* param);
void HALSIM_CancelCanReceiveMessageCallback(int32_t uid);

int32_t HALSIM_RegisterCanOpenStreamCallback(
    HAL_CAN_OpenStreamSessionCallback callback, void* param);
void HALSIM_CancelCanOpenStreamCallback(int32_t uid);

int32_t HALSIM_RegisterCanCloseStreamCallback(
    HAL_CAN_CloseStreamSessionCallback callback, void* param);
void HALSIM_CancelCanCloseStreamCallback(int32_t uid);

int32_t HALSIM_RegisterCanReadStreamCallback(
    HAL_CAN_ReadStreamSessionCallback callback, void* param);
void HALSIM_CancelCanReadStreamCallback(int32_t uid);

int32_t HALSIM_RegisterCanGetCANStatusCallback(
    HAL_CAN_GetCANStatusCallback callback, void* param);
void HALSIM_CancelCanGetCANStatusCallback(int32_t uid);

#ifdef __cplusplus
}  // extern "C"
#endif
