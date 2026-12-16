// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/CAN.h"

#include "PortsInternal.hpp"
#include "mockdata/CanDataInternal.hpp"
#include "mockdata/SystemcoreDataInternal.hpp"
#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/util/scope"

#if __has_include("../CANAPIInternal.hpp")
#include "../CANAPIInternal.hpp"
#else
#include "../cpp/CANAPIInternal.hpp"
#endif

using namespace wpi::hal;

static thread_local int sendDepth = 0;
static thread_local int receiveDepth = 0;

bool wpi::hal::can::IsInMessageCallback() {
  return sendDepth != 0 || receiveDepth != 0;
}

std::unique_lock<wpi::util::recursive_spinlock> CanData::LockReceive() {
  // A receive callback can close a device and need the send lock to stop a
  // timer. A send callback must never wait for that receive callback.
  if (sendDepth != 0) {
    return std::unique_lock{receiveMessage.GetMutex(), std::try_to_lock};
  }
  return std::unique_lock{receiveMessage.GetMutex()};
}

namespace wpi::hal::init {
void InitializeCAN() {}
}  // namespace wpi::hal::init

void CanData::SendMessage(int32_t busId, uint32_t messageId,
                          const struct HAL_CANMessage* message,
                          int32_t periodMs, int32_t* status) {
  ++sendDepth;
  wpi::util::scope_exit finish{[] { --sendDepth; }};
  sendMessage(busId, messageId, message, periodMs, status);
}

extern "C" {

void HAL_CAN_ReceiveMessage(int32_t busId, uint32_t messageId,
                            struct HAL_CANReceiveMessage* message,
                            int32_t* status) {
  auto lock = SimCanData->LockReceive();
  if (!lock) {
    *status = HAL_INCOMPATIBLE_STATE;
    return;
  }
  // Use a data size of 100 as call check. Difficult to add check to invoke
  // handler
  message->message.dataSize = 100;
  auto tmpStatus = *status;
  ++receiveDepth;
  wpi::util::scope_exit finish{[] { --receiveDepth; }};
  SimCanData->receiveMessage(busId, messageId, message, status);
  // If no handler invoked, return message not found
  if (message->message.dataSize == 100 && *status == tmpStatus) {
    *status = HAL_ERR_CANSessionMux_MessageNotFound;
  }
}
HAL_CANStreamHandle HAL_CAN_OpenStreamSession(int32_t busId, uint32_t messageId,
                                              uint32_t messageIDMask,
                                              uint32_t maxMessages,
                                              int32_t* status) {
  HAL_CANStreamHandle handle = 0;
  SimCanData->openStreamSession(&handle, busId, messageId, messageIDMask,
                                maxMessages, status);
  return handle;
}
void HAL_CAN_CloseStreamSession(HAL_CANStreamHandle sessionHandle) {
  SimCanData->closeStreamSession(sessionHandle);
}
void HAL_CAN_ReadStreamSession(HAL_CANStreamHandle sessionHandle,
                               struct HAL_CANStreamMessage* messages,
                               uint32_t messagesToRead, uint32_t* messagesRead,
                               int32_t* status) {
  SimCanData->readStreamSession(sessionHandle, messages, messagesToRead,
                                messagesRead, status);
}
void HAL_CAN_GetCANStatus(int32_t busId, float* percentBusUtilization,
                          uint32_t* busOffCount, uint32_t* txFullCount,
                          uint32_t* receiveErrorCount,
                          uint32_t* transmitErrorCount, int32_t* status) {
  SimCanData->getCANStatus(busId, percentBusUtilization, busOffCount,
                           txFullCount, receiveErrorCount, transmitErrorCount,
                           status);
}

void HAL_CAN_SetBusMode(int32_t busId, HAL_CANBusMode mode, int32_t* status) {
  if (busId < 0 || busId >= NUM_SYSTEMCORE_CAN_BUSES) {
    *status = MakeErrorIndexOutOfRange(HAL_RESOURCE_OUT_OF_RANGE,
                                       "Invalid Index for CAN bus mode", 0,
                                       NUM_SYSTEMCORE_CAN_BUSES - 1, busId);
    return;
  }
  if (mode != HAL_CAN_BUS_MODE_CLASSIC && mode != HAL_CAN_BUS_MODE_FD_5M) {
    *status = MakeError(HAL_PARAMETER_OUT_OF_RANGE,
                        "CAN bus mode must be CLASSIC or FD_5M");
    return;
  }
  SimSystemcoreData->canBusMode[busId] = mode;
  *status = HAL_SUCCESS;
}

HAL_CANBusMode HAL_CAN_GetBusMode(int32_t busId, int32_t* status) {
  if (busId < 0 || busId >= NUM_SYSTEMCORE_CAN_BUSES) {
    *status = MakeErrorIndexOutOfRange(HAL_RESOURCE_OUT_OF_RANGE,
                                       "Invalid Index for CAN bus mode", 0,
                                       NUM_SYSTEMCORE_CAN_BUSES - 1, busId);
    return HAL_CAN_BUS_MODE_UNKNOWN;
  }
  *status = HAL_SUCCESS;
  return SimSystemcoreData->canBusMode[busId];
}

}  // extern "C"
