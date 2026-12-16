// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/CANAPI.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "CANAPIInternal.hpp"
#include "HALInitializer.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/HandlesInternal.hpp"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/mutex.hpp"
#include "wpi/util/scope"
#include "wpi/util/timestamp.hpp"

// Published source archives place the contents of cpp/ at the archive root.
#ifdef __FIRST_SYSTEMCORE__
#if __has_include("systemcore/CANInternal.hpp")
#include "systemcore/CANInternal.hpp"
#include "systemcore/PortsInternal.hpp"
#else
#include "../systemcore/CANInternal.hpp"
#include "../systemcore/PortsInternal.hpp"
#endif
#else
#if __has_include("sim/PortsInternal.hpp")
#include "sim/PortsInternal.hpp"
#include "sim/mockdata/CanDataInternal.hpp"
#else
#include "../sim/PortsInternal.hpp"
#include "../sim/mockdata/CanDataInternal.hpp"
#endif
#endif

using namespace wpi::hal;

namespace {

struct Sample {
  HAL_CANReceiveMessage packet;
  uint64_t sequence;
};

struct CANStorage {
  int32_t busId;
  uint32_t baseId;
  std::atomic<bool> closed{false};
  std::atomic<unsigned> activeSends{0};
  std::atomic<bool> mayHaveRepeats{false};
#ifdef __FIRST_SYSTEMCORE__
  wpi::util::mutex receivesMutex;
#endif
  uint64_t sequence = 0;
  wpi::util::SmallDenseMap<uint32_t, Sample> receives;

  uint32_t MessageId(int32_t apiId) const {
    return baseId | ((apiId & 0x3ff) << 6);
  }
};

struct SendRequest {
  int32_t busId;
  uint32_t id;
  const HAL_CANMessage* message;
  int32_t periodMs;
  int64_t* sendTime = nullptr;
#ifdef __FIRST_SYSTEMCORE__
  CANPeriodicSendCallback callback = nullptr;
  void* param = nullptr;
#endif

  // A raw send has no handle. If accepted, it supersedes the previous owner.
  bool Send(int32_t* status, HAL_CANHandle handle = HAL_INVALID_HANDLE,
            CANStorage* can = nullptr) const;

  // Report whether the backend applied the change independently of any
  // transmit error. The caller holds the bus lock and reserves this ID.
  bool Dispatch(int32_t* status) const {
#ifdef __FIRST_SYSTEMCORE__
    return SendCANMessageWithPeriodicCallback(
        busId, id, message, periodMs, callback, param, status, sendTime);
#else
    if (sendTime) {
      *sendTime = wpi::util::Now();
    }
    SimCanData->SendMessage(busId, id, message, periodMs, status);
    // A queue warning can accompany a successfully scheduled repeating frame.
    return *status == 0 ||
           (periodMs > 0 &&
            (*status == HAL_WARN_CANSessionMux_TxQueueFull ||
             *status == HAL_WARN_CANSessionMux_SocketBufferFull));
#endif
  }
};

// The scheduler has one timer per bus and full CAN ID. Multiple handles can
// address the same frame, so only its last writer may cancel it on cleanup.
struct BusSends {
#ifdef __FIRST_SYSTEMCORE__
  wpi::util::mutex mutex;
  auto& GetMutex() { return mutex; }
#else
  // Reuse the recursive callback lock. A simulation callback may close the
  // handle or reset all handles before the send has returned.
  auto& GetMutex() { return SimCanData->sendMessage.GetMutex(); }
#endif
  wpi::util::SmallDenseMap<uint32_t, HAL_CANHandle> owners;

  void Stop(int32_t busId, uint32_t id) {
    // Keep the ID busy through synchronous stop callbacks.
    owners[id] = HAL_INVALID_HANDLE;
    HAL_CANMessage message{};
    int32_t status = 0;
    SendRequest{busId, id, &message, HAL_CAN_SEND_PERIOD_STOP_REPEATING}
        .Dispatch(&status);
    owners.erase(id);
  }

  void Close(const CANStorage& can, HAL_CANHandle handle) {
    // Read-only handles can close without waiting on unrelated sends.
    if (can.activeSends == 0 && !can.mayHaveRepeats) {
      return;
    }
    std::scoped_lock lock{GetMutex()};
    // A callback can change the map, including the owner of a later frame.
    std::vector<uint32_t> ids;
    for (const auto& [id, owner] : owners) {
      if (owner == handle) {
        ids.push_back(id);
      }
    }
    for (auto id : ids) {
      if (owners.lookup(id) == handle) {
        Stop(can.busId, id);
      }
    }
  }
};

class CANHandles final : public HandleBase {
 public:
  HAL_CANHandle Allocate(int32_t busId, uint32_t baseId) {
    auto can = std::make_shared<CANStorage>();
    can->busId = busId;
    can->baseId = baseId;
    std::scoped_lock lock{m_mutex};
    // A delayed caller must never resolve to a new allocation. Use the full
    // 24-bit identifier space and don't rewind it on simulation resets.
    if (!isHandleType(m_nextHandle, HAL_HandleEnum::CAN)) {
      return HAL_INVALID_HANDLE;
    }
    auto handle = m_nextHandle++;
    m_handles.emplace(handle, std::move(can));
    return handle;
  }

  std::shared_ptr<CANStorage> Get(HAL_CANHandle handle, int32_t* status) {
    std::scoped_lock lock{m_mutex};
    auto it = m_handles.find(handle);
    if (it == m_handles.end()) {
      *status = HAL_HANDLE_ERROR;
      return nullptr;
    }
    return it->second;
  }

  bool IsOpen(HAL_CANHandle handle) {
    std::scoped_lock lock{m_mutex};
    return m_handles.contains(handle);
  }

  void Free(HAL_CANHandle handle) {
    std::shared_ptr<CANStorage> can;
    {
      std::scoped_lock lock{m_mutex};
      auto it = m_handles.find(handle);
      if (it == m_handles.end()) {
        return;
      }
      can = std::move(it->second);
      can->closed = true;
      m_handles.erase(it);
    }
    sends[can->busId].Close(*can, handle);
  }

  void ResetHandles() override {
    decltype(m_handles) old;
    {
      std::scoped_lock lock{m_mutex};
      old.swap(m_handles);
      for (auto& [handle, can] : old) {
        can->closed = true;
      }
    }
    // Stop immediately, even if a reader still holds a shared reference.
    for (auto& [handle, can] : old) {
      sends[can->busId].Close(*can, handle);
    }
  }

  std::array<BusSends, NUM_CAN_BUSES> sends;

 private:
  wpi::util::mutex m_mutex;
  HAL_CANHandle m_nextHandle = createHandle(0, HAL_HandleEnum::CAN, 0);
  std::unordered_map<HAL_CANHandle, std::shared_ptr<CANStorage>> m_handles;
};

CANHandles* canHandles;

bool SendRequest::Send(int32_t* status, HAL_CANHandle handle,
                       CANStorage* can) const {
  // Reject invalid requests before changing ownership of an existing timer.
  if (busId < 0 || busId >= NUM_CAN_BUSES || !message ||
      message->dataSize > sizeof(message->data) ||
      (message->dataSize > 8 && !(message->flags & HAL_CAN_FD_DATALENGTH)) ||
      periodMs < HAL_CAN_SEND_PERIOD_STOP_REPEATING ||
      (busId >= NUM_SYSTEMCORE_CAN_BUSES &&
       (message->flags & (HAL_CAN_FD_DATALENGTH | HAL_CAN_FD_BITRATESWITCH)))) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return false;
  }
  auto& bus = canHandles->sends[busId];
  std::scoped_lock lock{bus.GetMutex()};
  // Publish before checking closed so a concurrent close either waits for
  // this send or prevents it. Simulation callbacks can nest sends.
  if (can) {
    ++can->activeSends;
  }
  wpi::util::scope_exit finish{[can] {
    if (can) {
      --can->activeSends;
    }
  }};
  if (can && can->closed) {
    *status = HAL_HANDLE_ERROR;
    return false;
  }
  // A recursive write to this ID could outlive a stop from another callback.
  auto it = bus.owners.find(id);
  if (it != bus.owners.end() && it->second == HAL_INVALID_HANDLE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return false;
  }
  auto previous = it == bus.owners.end() ? HAL_INVALID_HANDLE : it->second;
  bus.owners[id] = HAL_INVALID_HANDLE;
  *status = 0;
  bool accepted = Dispatch(status);
  auto owner = previous;
  if (accepted) {
    owner = periodMs > 0 ? handle : HAL_INVALID_HANDLE;
  }
  if (owner == HAL_INVALID_HANDLE) {
    bus.owners.erase(id);
  } else if (owner == handle ? can->closed.load()
                             : !canHandles->IsOpen(owner)) {
    // A callback closed the owner while this ID was busy. Finish the
    // cancellation after the last callback, even on a rejected replacement.
    bus.Stop(busId, id);
  } else {
    bus.owners[id] = owner;
    if (owner == handle) {
      can->mayHaveRepeats = true;
    }
  }
  if (can && can->closed) {
    *status = HAL_HANDLE_ERROR;
    return false;
  }
  return accepted && periodMs > 0;
}

void ReadPacket(HAL_CANHandle handle, int32_t apiId,
                HAL_CANReceiveMessage* message, int32_t* status, bool latest,
                int32_t expectedSize = -1) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return;
  }
  auto id = can->MessageId(apiId);
#ifdef __FIRST_SYSTEMCORE__
  std::scoped_lock lock{can->receivesMutex};
#else
  auto lock = SimCanData->LockReceive();
  if (!lock) {
    *status = HAL_INCOMPATIBLE_STATE;
    return;
  }
#endif
  if (can->closed) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  // Assign delivery order before a nested simulation read can publish
  // another packet at exactly the same timestamp.
  auto sequence = ++can->sequence;
  *status = 0;
  HAL_CAN_ReceiveMessage(can->busId, id, message, status);
  if (can->closed) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  auto it = can->receives.find(id);
  if (*status == 0) {
    if (message->message.dataSize > sizeof(message->message.data) ||
        (expectedSize >= 0 && message->message.dataSize != expectedSize)) {
      *status = HAL_ERR_CANSessionMux_InvalidBuffer;
      return;
    }
    if (it == can->receives.end() ||
        message->timeStamp > it->second.packet.timeStamp ||
        (message->timeStamp == it->second.packet.timeStamp &&
         sequence > it->second.sequence)) {
      can->receives[id] = Sample{*message, sequence};
      return;
    }
    // A new-packet read returns its own delivery even if the cache is newer.
  } else if (*status != HAL_ERR_CANSessionMux_MessageNotFound) {
    return;
  }
  if (latest && it != can->receives.end()) {
    if (expectedSize >= 0 &&
        it->second.packet.message.dataSize != expectedSize) {
      *status = HAL_ERR_CANSessionMux_InvalidBuffer;
      return;
    }
    *message = it->second.packet;
    *status = 0;
  }
}

}  // namespace

namespace wpi::hal::init {
void InitializeCANAPI() {
  static CANHandles handles;
  canHandles = &handles;
}
}  // namespace wpi::hal::init

void wpi::hal::can::ReadCANPacketTimeout(HAL_CANHandle handle, int32_t apiId,
                                         HAL_CANReceiveMessage* message,
                                         int64_t timeoutMs,
                                         int32_t expectedSize,
                                         int32_t* status) {
  ReadPacket(handle, apiId, message, status, true, expectedSize);
  if (*status == 0) {
    int64_t now = wpi::util::Now();
    if (message->timeStamp < now - timeoutMs * 1'000'000) {
      *status = HAL_CAN_TIMEOUT;
    }
  }
}

bool wpi::hal::can::WriteCANPacket(HAL_CANHandle handle, int32_t apiId,
                                   const HAL_CANMessage* message,
                                   int32_t periodMs, int32_t* status,
                                   bool remote, int64_t* sendTime) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return false;
  }
  auto id = can->MessageId(apiId);
  if (remote) {
    id |= HAL_CAN_IS_FRAME_REMOTE;
  }
  return SendRequest{can->busId, id, message, periodMs, sendTime}.Send(
      status, handle, can.get());
}

#ifdef __FIRST_SYSTEMCORE__
bool wpi::hal::WriteCANPacketRepeatingWithCallback(
    HAL_CANHandle handle, int32_t apiId, const HAL_CANMessage* message,
    int32_t repeatMs, CANPeriodicSendCallback callback, void* param,
    int32_t* status) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return false;
  }
  return SendRequest{
      can->busId, can->MessageId(apiId), message, repeatMs, nullptr, callback,
      param}
      .Send(status, handle, can.get());
}
#else
int32_t wpi::hal::can::GetCANModuleFromHandle(HAL_CANHandle handle,
                                              int32_t* status) {
  auto can = canHandles->Get(handle, status);
  return can ? static_cast<int32_t>(can->baseId & 0x3f) : -1;
}
#endif

extern "C" {

void HAL_CAN_SendMessage(int32_t busId, uint32_t messageId,
                         const HAL_CANMessage* message, int32_t periodMs,
                         int32_t* status) {
  wpi::hal::init::CheckInit();
  // SocketCAN uses the 29 identifier bits plus the RTR and format flags.
  messageId &= 0x1FFFFFFF | HAL_CAN_IS_FRAME_REMOTE | HAL_CAN_IS_FRAME_11BIT;
  SendRequest{busId, messageId, message, periodMs}.Send(status);
}

HAL_CANHandle HAL_InitializeCAN(int32_t busId, HAL_CANManufacturer manufacturer,
                                int32_t deviceId, HAL_CANDeviceType deviceType,
                                int32_t* status) {
  wpi::hal::init::CheckInit();
  if (busId < 0 || busId >= NUM_CAN_BUSES) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return HAL_INVALID_HANDLE;
  }
  uint32_t baseId = ((static_cast<uint32_t>(deviceType) & 0x1f) << 24) |
                    ((static_cast<uint32_t>(manufacturer) & 0xff) << 16) |
                    (deviceId & 0x3f);
  auto handle = canHandles->Allocate(busId, baseId);
  *status = handle == HAL_INVALID_HANDLE ? HAL_NO_AVAILABLE_RESOURCES : 0;
  return handle;
}

void HAL_CleanCAN(HAL_CANHandle handle) {
  canHandles->Free(handle);
}

void HAL_WriteCANPacket(HAL_CANHandle handle, int32_t apiId,
                        const HAL_CANMessage* message, int32_t* status) {
  can::WriteCANPacket(handle, apiId, message, HAL_CAN_SEND_PERIOD_NO_REPEAT,
                      status);
}

void HAL_WriteCANPacketRepeating(HAL_CANHandle handle, int32_t apiId,
                                 const HAL_CANMessage* message,
                                 int32_t repeatMs, int32_t* status) {
  can::WriteCANPacket(handle, apiId, message, repeatMs, status);
}

void HAL_WriteCANRTRFrame(HAL_CANHandle handle, int32_t apiId,
                          const HAL_CANMessage* message, int32_t* status) {
  can::WriteCANPacket(handle, apiId, message, HAL_CAN_SEND_PERIOD_NO_REPEAT,
                      status, true);
}

void HAL_StopCANPacketRepeating(HAL_CANHandle handle, int32_t apiId,
                                int32_t* status) {
  HAL_CANMessage message{};
  can::WriteCANPacket(handle, apiId, &message,
                      HAL_CAN_SEND_PERIOD_STOP_REPEATING, status);
}

void HAL_ReadCANPacketNew(HAL_CANHandle handle, int32_t apiId,
                          HAL_CANReceiveMessage* message, int32_t* status) {
  ReadPacket(handle, apiId, message, status, false);
}

void HAL_ReadCANPacketLatest(HAL_CANHandle handle, int32_t apiId,
                             HAL_CANReceiveMessage* message, int32_t* status) {
  ReadPacket(handle, apiId, message, status, true);
}

void HAL_ReadCANPacketTimeout(HAL_CANHandle handle, int32_t apiId,
                              HAL_CANReceiveMessage* message, int32_t timeoutMs,
                              int32_t* status) {
  can::ReadCANPacketTimeout(handle, apiId, message, timeoutMs, -1, status);
}

uint32_t HAL_StartCANStream(HAL_CANHandle handle, int32_t apiId, int32_t depth,
                            int32_t* status) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return 0;
  }
  return HAL_CAN_OpenStreamSession(can->busId, can->MessageId(apiId),
                                   0x1FFFFFFF, depth, status);
}

}  // extern "C"
