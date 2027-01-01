// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/CANAPI.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "CANAPIInternal.hpp"
#include "HALInitializer.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/HandlesInternal.hpp"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/SmallVector.hpp"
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
#include "wpi/util/SmallSet.hpp"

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

  std::function<void()> onClosed;

  // Protected by the bus mutex.
  bool cleanupPending = false;
  std::optional<uint32_t> repeatingId;
#ifndef __FIRST_SYSTEMCORE__
  // Simulation releases the bus lock to run reentrant callbacks. A send
  // counts against the old owner until we know if its timer was replaced.
  unsigned activeSends = 0;
  bool replacing = false;
#endif

  wpi::util::mutex receivesMutex;
#ifndef __FIRST_SYSTEMCORE__
  std::condition_variable_any receiveChanged;
  wpi::util::SmallDenseMap<uint32_t, std::thread::id> readers;
#endif
  uint64_t sequence = 0;
  wpi::util::SmallDenseMap<uint32_t, Sample> receives;

  void MarkClosed() {
    std::scoped_lock lock{receivesMutex};
    closed = true;
#ifndef __FIRST_SYSTEMCORE__
    receiveChanged.notify_all();
#endif
  }

  // Exactly one sender or reset takes responsibility for a deferred close.
  bool TakeCleanup() {
#ifndef __FIRST_SYSTEMCORE__
    if (activeSends) {
      return false;
    }
#endif
    return std::exchange(cleanupPending, false);
  }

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
  bool Send(int32_t* status, const std::shared_ptr<CANStorage>& can = {},
            bool replace = false) const;

  // Report whether the backend applied the change independently of any
  // transmit error. The caller holds a reservation for this ID.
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
  wpi::util::mutex mutex;
  wpi::util::SmallDenseMap<uint32_t, std::shared_ptr<CANStorage>> owners;

#ifndef __FIRST_SYSTEMCORE__
  std::condition_variable_any changed;
  wpi::util::SmallSet<uint32_t, 4> busy;
#endif

  bool Drain(std::unique_lock<wpi::util::mutex>& lock, CANStorage& can) {
#ifndef __FIRST_SYSTEMCORE__
    changed.notify_all();
    if (can.activeSends && can::IsInMessageCallback()) {
      // A callback cannot wait for the send that invoked it.
      can.cleanupPending = true;
      return false;
    }
    changed.wait(lock, [&] { return !can.activeSends; });
#endif
    return true;
  }

  // Only accepted changes affect ownership. A raw send or a one-shot
  // replaces the old timer without installing a new owner.
  void SetOwner(uint32_t id, const std::shared_ptr<CANStorage>& owner = {}) {
    auto it = owners.find(id);
    if (it != owners.end() && it->second->repeatingId == id) {
      it->second->repeatingId.reset();
    }
    if (owner) {
      owners[id] = owner;
    } else if (it != owners.end()) {
      owners.erase(it);
    }
  }

  void PrepareReset(std::vector<std::shared_ptr<CANStorage>>& retry) {
    std::scoped_lock lock{mutex};
#ifndef __FIRST_SYSTEMCORE__
    changed.notify_all();
#endif
    for (auto& [id, owner] : owners) {
      if (owner->TakeCleanup()) {
        retry.push_back(owner);
      }
    }
  }

  bool Stop(std::unique_lock<wpi::util::mutex>& lock, int32_t busId,
            uint32_t id) {
#ifndef __FIRST_SYSTEMCORE__
    busy.insert(id);
    lock.unlock();
    wpi::util::scope_exit finish{[&] {
      lock.lock();
      busy.erase(id);
    }};
#endif
    HAL_CANMessage message{};
    int32_t status = 0;
    SendRequest stop{busId, id, &message, HAL_CAN_SEND_PERIOD_STOP_REPEATING};
    if (stop.Dispatch(&status)) {
      return true;
    }
    // Retry a transient rejection once while the ID is still reserved.
    status = 0;
    return stop.Dispatch(&status);
  }

  void Close(const std::shared_ptr<CANStorage>& can) {
    std::unique_lock lock{mutex};
    if (!Drain(lock, *can)) {
      return;
    }

    // A closed handle cannot acquire more timers. Try every owned ID even
    // if a stop fails or a callback replaces another timer.
    wpi::util::SmallVector<uint32_t, 4> owned;
    for (const auto& [id, owner] : owners) {
      if (owner == can) {
        owned.push_back(id);
      }
    }
    bool rejected = false;
    for (auto id : owned) {
#ifndef __FIRST_SYSTEMCORE__
      if (owners.lookup(id) != can) {
        continue;
      }
#endif
      if (Stop(lock, can->busId, id)) {
        SetOwner(id);
      } else {
        rejected = true;
      }
      if (!Drain(lock, *can)) {
        return;
      }
    }
    if (rejected &&
        std::any_of(owners.begin(), owners.end(),
                    [&](const auto& e) { return e.second == can; })) {
      // A later replacement or reset will resume cleanup.
      can->cleanupPending = true;
      return;
    }
    lock.unlock();
    if (auto onClosed = std::move(can->onClosed)) {
      onClosed();
    }
  }
};

// Systemcore serializes sends on its write loop. Its periodic callbacks can
// read CAN but cannot send, so the bus lock alone protects the entire dispatch.
// Simulation callbacks can send or close handles and need explicit reservations
// for the affected IDs while the lock is released.
struct SendOperation {
  BusSends& bus;
  const std::shared_ptr<CANStorage>& sender;
  const SendRequest& request;
  bool replace;

  std::unique_lock<wpi::util::mutex> lock{bus.mutex};
  std::shared_ptr<CANStorage> previous{};
  std::optional<uint32_t> stop{};
  bool stopped = false;
  bool accepted = false;

#ifndef __FIRST_SYSTEMCORE__
  bool Busy() const {
    if (bus.busy.contains(request.id)) {
      return true;
    }
    return replace &&
           (sender->replacing ||
            (sender->repeatingId && bus.busy.contains(*sender->repeatingId)));
  }
#endif

  bool Begin(int32_t* status) {
#ifndef __FIRST_SYSTEMCORE__
    while (!(sender && sender->closed) && Busy()) {
      // A callback cannot wait for a dispatch that needs it to return.
      if (can::IsInMessageCallback()) {
        *status = HAL_INCOMPATIBLE_STATE;
        return false;
      }
      bus.changed.wait(lock);
    }
#endif
    if (sender && sender->closed) {
      *status = HAL_HANDLE_ERROR;
      return false;
    }
    if (auto owner = bus.owners.lookup(request.id); owner != sender) {
      previous = std::move(owner);
    }
    if (replace && sender->repeatingId != request.id) {
      stop = sender->repeatingId;
    }
#ifndef __FIRST_SYSTEMCORE__
    bus.busy.insert(request.id);
    if (stop) {
      bus.busy.insert(*stop);
    }
    if (previous) {
      ++previous->activeSends;
    }
    if (sender) {
      ++sender->activeSends;
      if (replace) {
        sender->replacing = true;
      }
    }
    lock.unlock();
#endif
    return true;
  }

  void Finish() {
#ifndef __FIRST_SYSTEMCORE__
    lock.lock();
    bus.busy.erase(request.id);
    if (stop) {
      bus.busy.erase(*stop);
    }
    if (previous) {
      --previous->activeSends;
    }
    if (sender) {
      --sender->activeSends;
      if (replace) {
        sender->replacing = false;
      }
    }
    bus.changed.notify_all();
#endif
    if (stopped) {
      bus.SetOwner(*stop);
    }
    if (accepted) {
      bus.SetOwner(request.id, request.periodMs > 0 ? sender : nullptr);
      if (replace) {
        sender->repeatingId = request.id;
      }
    }
    bool closePrevious = previous && previous->TakeCleanup();
    bool closeSender = sender && sender->TakeCleanup();
    lock.unlock();
    if (closePrevious) {
      bus.Close(previous);
    }
    if (closeSender) {
      bus.Close(sender);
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

  void Free(HAL_CANHandle handle, std::function<void()> onClosed = {}) {
    std::shared_ptr<CANStorage> can;
    {
      std::scoped_lock lock{m_mutex};
      auto it = m_handles.find(handle);
      if (it == m_handles.end()) {
        return;
      }
      can = std::move(it->second);
      can->onClosed = std::move(onClosed);
      can->MarkClosed();
      m_handles.erase(it);
    }
    sends[can->busId].Close(can);
  }

  void ResetHandles() override {
    decltype(m_handles) old;
    {
      std::scoped_lock lock{m_mutex};
      old.swap(m_handles);
      for (auto& [handle, can] : old) {
        can->MarkClosed();
      }
    }
    // Wake every bus under its mutex before any stop callback can wait for
    // a writer blocked on a different bus.
    std::vector<std::shared_ptr<CANStorage>> retry;
    for (auto& bus : sends) {
      bus.PrepareReset(retry);
    }
    for (auto& can : retry) {
      sends[can->busId].Close(can);
    }
    for (auto& [handle, can] : old) {
      sends[can->busId].Close(can);
    }
  }

  std::array<BusSends, NUM_CAN_BUSES> sends;

 private:
  wpi::util::mutex m_mutex;
  HAL_CANHandle m_nextHandle = createHandle(0, HAL_HandleEnum::CAN, 0);
  std::unordered_map<HAL_CANHandle, std::shared_ptr<CANStorage>> m_handles;
};

CANHandles* canHandles;

bool SendRequest::Send(int32_t* status, const std::shared_ptr<CANStorage>& can,
                       bool replace) const {
  // Reject invalid requests before changing ownership of an existing timer.
  if (busId < 0 || busId >= NUM_CAN_BUSES || !message ||
      message->dataSize > sizeof(message->data) ||
      (message->dataSize > 8 && !(message->flags & HAL_CAN_FD_DATALENGTH)) ||
      periodMs < HAL_CAN_SEND_PERIOD_STOP_REPEATING ||
      (replace && periodMs <= 0) ||
      (busId >= NUM_SYSTEMCORE_CAN_BUSES &&
       (message->flags & (HAL_CAN_FD_DATALENGTH | HAL_CAN_FD_BITRATESWITCH)))) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return false;
  }
  auto& bus = canHandles->sends[busId];
  SendOperation op{bus, can, *this, replace};
  if (!op.Begin(status)) {
    return false;
  }
  {
    wpi::util::scope_exit finish{[&] { op.Finish(); }};
    // Both IDs stay reserved through the stop/start pair. The backend may
    // invoke callbacks that close either handle or issue unrelated sends.
    *status = 0;
    if (op.stop) {
      HAL_CANMessage empty{};
      op.stopped = SendRequest{busId, *op.stop, &empty,
                               HAL_CAN_SEND_PERIOD_STOP_REPEATING}
                       .Dispatch(status);
    }
    if ((!op.stop || op.stopped) && (!can || !can->closed)) {
      *status = 0;
      op.accepted = Dispatch(status);
    }
  }
  if (can && can->closed) {
    *status = HAL_HANDLE_ERROR;
    return false;
  }
  return op.accepted && periodMs > 0;
}

void ReadPacket(HAL_CANHandle handle, int32_t apiId,
                HAL_CANReceiveMessage* message, int32_t* status, bool latest,
                int32_t expectedSize = -1) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return;
  }
  auto id = can->MessageId(apiId);
  std::unique_lock lock{can->receivesMutex};
#ifdef __FIRST_SYSTEMCORE__
  // The hardware backend only copies a cached frame. Keep the handle locked
  // through publication so close and another read cannot overtake this one.
  if (can->closed) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
  auto sequence = ++can->sequence;
  *status = 0;
  HAL_CAN_ReceiveMessage(can->busId, id, message, status);
#else
  // Reserve this ID before assigning the sequence. Otherwise a delayed
  // reader can consume the newer of two equal-timestamp packets with an
  // older sequence. Nested reads on this thread share the reservation.
  auto self = std::this_thread::get_id();
  bool outermost;
  for (;;) {
    if (can->closed) {
      *status = HAL_HANDLE_ERROR;
      return;
    }
    auto [it, inserted] = can->readers.try_emplace(id, self);
    if (inserted || it->second == self) {
      outermost = inserted;
      break;
    }
    // The other reader may be waiting for this callback to return.
    if (can::IsInMessageCallback()) {
      *status = HAL_INCOMPATIBLE_STATE;
      return;
    }
    can->receiveChanged.wait(lock);
  }
  auto sequence = ++can->sequence;
  *status = 0;
  {
    lock.unlock();
    wpi::util::scope_exit finish{[&] {
      lock.lock();
      if (outermost) {
        can->readers.erase(id);
        can->receiveChanged.notify_all();
      }
    }};
    HAL_CAN_ReceiveMessage(can->busId, id, message, status);
  }
  if (can->closed) {
    *status = HAL_HANDLE_ERROR;
    return;
  }
#endif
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
  return SendRequest{can->busId, id, message, periodMs, sendTime}.Send(status,
                                                                       can);
}

bool wpi::hal::can::ReplaceRepeatingPacket(HAL_CANHandle handle, int32_t apiId,
                                           const HAL_CANMessage* message,
                                           int32_t periodMs, int32_t* status) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return false;
  }
  return SendRequest{can->busId, can->MessageId(apiId), message, periodMs}.Send(
      status, can, true);
}

void wpi::hal::can::CleanCAN(HAL_CANHandle handle,
                             std::function<void()> onClosed) {
  canHandles->Free(handle, std::move(onClosed));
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
      .Send(status, can);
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
