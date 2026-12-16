// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/CANAPI.h"

#include <cstring>
#include <memory>

#include "CANAPIInternal.hpp"
#include "HALInitializer.hpp"
#include "wpi/hal/CAN.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/UnlimitedHandleResource.hpp"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/mutex.hpp"
#include "wpi/util/timestamp.hpp"

#ifdef __FIRST_SYSTEMCORE__
#include "../systemcore/CANInternal.hpp"
#include "../systemcore/PortsInternal.hpp"
#else
#include "../sim/PortsInternal.hpp"
#endif

using namespace wpi::hal;

namespace {
struct CANStorage {
  HAL_CANManufacturer manufacturer;
  HAL_CANDeviceType deviceType;
  int32_t busId;
  uint8_t deviceId;
  wpi::util::mutex periodicSendsMutex;
  wpi::util::SmallDenseMap<int32_t, int32_t> periodicSends;
  wpi::util::mutex receivesMutex;
  wpi::util::SmallDenseMap<int32_t, HAL_CANReceiveMessage> receives;
};
}  // namespace

static UnlimitedHandleResource<HAL_CANHandle, CANStorage, HAL_HandleEnum::CAN>*
    canHandles;

namespace wpi::hal::init {
void InitializeCANAPI() {
  static UnlimitedHandleResource<HAL_CANHandle, CANStorage, HAL_HandleEnum::CAN>
      cH;
  canHandles = &cH;
}
}  // namespace wpi::hal::init

static int32_t CreateCANId(CANStorage* storage, int32_t apiId) {
  int32_t createdId = 0;
  createdId |= (static_cast<int32_t>(storage->deviceType) & 0x1F) << 24;
  createdId |= (static_cast<int32_t>(storage->manufacturer) & 0xFF) << 16;
  createdId |= (apiId & 0x3FF) << 6;
  createdId |= (storage->deviceId & 0x3F);
  return createdId;
}

namespace {
template <typename Send>
void WriteCANPacketRepeatingImpl(HAL_CANHandle handle, int32_t apiId,
                                 int32_t repeatMs, int32_t* status, Send send) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  auto id = CreateCANId(can.get(), apiId);

  std::scoped_lock lock(can->periodicSendsMutex);
  send(can->busId, id);
  can->periodicSends[apiId] = repeatMs;
}
}  // namespace

#ifdef __FIRST_SYSTEMCORE__
void wpi::hal::WriteCANPacketRepeatingWithCallback(
    HAL_CANHandle handle, int32_t apiId, const HAL_CANMessage* message,
    int32_t repeatMs, CANPeriodicSendCallback callback, void* param,
    int32_t* status) {
  WriteCANPacketRepeatingImpl(
      handle, apiId, repeatMs, status, [&](int32_t busId, uint32_t id) {
        SendCANMessageWithPeriodicCallback(busId, id, message, repeatMs,
                                           callback, param, status);
      });
}
#else
int32_t wpi::hal::can::GetCANModuleFromHandle(HAL_CANHandle handle,
                                              int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return -1;
  }
  return can->deviceId;
}
#endif

extern "C" {

HAL_CANHandle HAL_InitializeCAN(int32_t busId, HAL_CANManufacturer manufacturer,
                                int32_t deviceId, HAL_CANDeviceType deviceType,
                                int32_t* status) {
  wpi::hal::init::CheckInit();

  if (busId < 0 || busId > wpi::hal::NUM_CAN_BUSES) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return HAL_INVALID_HANDLE;
  }

  auto can = std::make_shared<CANStorage>();

  auto handle = canHandles->Allocate(can);

  if (handle == HAL_INVALID_HANDLE) {
    *status = HAL_NO_AVAILABLE_RESOURCES;
    return HAL_INVALID_HANDLE;
  }

  can->busId = busId;
  can->deviceId = deviceId;
  can->deviceType = deviceType;
  can->manufacturer = manufacturer;

  return handle;
}

void HAL_CleanCAN(HAL_CANHandle handle) {
  auto data = canHandles->Free(handle);
  if (data == nullptr) {
    return;
  }

  std::scoped_lock lock(data->periodicSendsMutex);

  for (auto&& i : data->periodicSends) {
    int32_t s = 0;
    auto id = CreateCANId(data.get(), i.first);
    HAL_CANMessage message;
    std::memset(&message, 0, sizeof(message));
    HAL_CAN_SendMessage(data->busId, id, &message,
                        HAL_CAN_SEND_PERIOD_STOP_REPEATING, &s);
    i.second = -1;
  }
}

void HAL_WriteCANPacket(HAL_CANHandle handle, int32_t apiId,
                        const struct HAL_CANMessage* message, int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  auto id = CreateCANId(can.get(), apiId);

  std::scoped_lock lock(can->periodicSendsMutex);
  HAL_CAN_SendMessage(can->busId, id, message, HAL_CAN_SEND_PERIOD_NO_REPEAT,
                      status);
  can->periodicSends[apiId] = -1;
}

void HAL_WriteCANPacketRepeating(HAL_CANHandle handle, int32_t apiId,
                                 const struct HAL_CANMessage* message,
                                 int32_t repeatMs, int32_t* status) {
  WriteCANPacketRepeatingImpl(
      handle, apiId, repeatMs, status, [&](int32_t busId, uint32_t id) {
        HAL_CAN_SendMessage(busId, id, message, repeatMs, status);
      });
}

void HAL_WriteCANRTRFrame(HAL_CANHandle handle, int32_t apiId,
                          const struct HAL_CANMessage* message,
                          int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  auto id = CreateCANId(can.get(), apiId);
  id |= HAL_CAN_IS_FRAME_REMOTE;

  std::scoped_lock lock(can->periodicSendsMutex);
  HAL_CAN_SendMessage(can->busId, id, message, HAL_CAN_SEND_PERIOD_NO_REPEAT,
                      status);
  can->periodicSends[apiId] = -1;
}

void HAL_StopCANPacketRepeating(HAL_CANHandle handle, int32_t apiId,
                                int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  auto id = CreateCANId(can.get(), apiId);

  HAL_CANMessage message;
  std::memset(&message, 0, sizeof(message));

  std::scoped_lock lock(can->periodicSendsMutex);
  HAL_CAN_SendMessage(can->busId, id, &message,
                      HAL_CAN_SEND_PERIOD_STOP_REPEATING, status);
  can->periodicSends[apiId] = -1;
}

void HAL_ReadCANPacketNew(HAL_CANHandle handle, int32_t apiId,
                          struct HAL_CANReceiveMessage* message,
                          int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  uint32_t messageId = CreateCANId(can.get(), apiId);

  HAL_CAN_ReceiveMessage(can->busId, messageId, message, status);

  if (*status == 0) {
    std::scoped_lock lock(can->receivesMutex);
    can->receives[messageId] = *message;
  }
}

void HAL_ReadCANPacketLatest(HAL_CANHandle handle, int32_t apiId,
                             struct HAL_CANReceiveMessage* message,
                             int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  uint32_t messageId = CreateCANId(can.get(), apiId);

  HAL_CAN_ReceiveMessage(can->busId, messageId, message, status);

  std::scoped_lock lock(can->receivesMutex);
  if (*status == 0) {
    // fresh update
    can->receives[messageId] = *message;
  } else {
    auto i = can->receives.find(messageId);
    if (i != can->receives.end()) {
      // Read the data from the stored message into the output
      *message = i->second;
      *status = 0;
    }
  }
}

void HAL_ReadCANPacketTimeout(HAL_CANHandle handle, int32_t apiId,
                              struct HAL_CANReceiveMessage* message,
                              int32_t timeoutMs, int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  uint32_t messageId = CreateCANId(can.get(), apiId);

  HAL_CAN_ReceiveMessage(can->busId, messageId, message, status);

  std::scoped_lock lock(can->receivesMutex);
  if (*status == 0) {
    // fresh update
    can->receives[messageId] = *message;
  } else {
    auto i = can->receives.find(messageId);
    if (i != can->receives.end()) {
      // Found, check if new enough
      int64_t now = wpi::util::Now();
      if (now - i->second.timeStamp >
          (static_cast<int64_t>(timeoutMs) * 1'000'000)) {
        // Timeout, return bad status
        *status = HAL_CAN_TIMEOUT;
        return;
      }
      // Read the data from the stored message into the output
      *message = i->second;
      *status = 0;
    }
  }
}

uint32_t HAL_StartCANStream(HAL_CANHandle handle, int32_t apiId, int32_t depth,
                            int32_t* status) {
  auto can = canHandles->Get(handle);
  if (!can) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  uint32_t messageId = CreateCANId(can.get(), apiId);

  uint32_t session = HAL_CAN_OpenStreamSession(can->busId, messageId,
                                               0x1FFFFFFF, depth, status);
  return session;
}
}  // extern "C"
