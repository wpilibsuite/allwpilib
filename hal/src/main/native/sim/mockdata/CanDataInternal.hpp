// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <atomic>

#include "wpi/hal/simulation/CanData.h"
#include "wpi/hal/simulation/SimCallbackRegistry.hpp"

namespace wpi::hal {

class CanData {
  HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(SendMessage)
  HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(ReceiveMessage)
  HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(OpenStream)
  HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(CloseStream)
  HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(ReadStream)
  HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(GetCanStatus)

 public:
  SimCallbackRegistry<HAL_CAN_SendMessageCallback, GetSendMessageName>
      sendMessage;
  SimCallbackRegistry<HAL_CAN_ReceiveMessageCallback, GetReceiveMessageName>
      receiveMessage;
  SimCallbackRegistry<HAL_CAN_OpenStreamSessionCallback, GetOpenStreamName>
      openStreamSession;
  SimCallbackRegistry<HAL_CAN_CloseStreamSessionCallback, GetCloseStreamName>
      closeStreamSession;
  SimCallbackRegistry<HAL_CAN_ReadStreamSessionCallback, GetReadStreamName>
      readStreamSession;
  SimCallbackRegistry<HAL_CAN_GetCANStatusCallback, GetGetCanStatusName>
      getCANStatus;

  void SendMessage(int32_t busId, uint32_t messageId,
                   const HAL_CANMessage* message, int32_t periodMs,
                   int32_t* status);
  void ReceiveMessage(int32_t busId, uint32_t messageId,
                      HAL_CANReceiveMessage* message, int32_t* status,
                      const std::atomic<bool>* closed = nullptr);
  void NotifyHandleClosed();
  void ResetData();
};

extern CanData* SimCanData;

}  // namespace wpi::hal
