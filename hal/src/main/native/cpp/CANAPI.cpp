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

  // Protected by the bus mutex. A replacement also counts against the old
  // owner until the backend reports whether the old timer is still running.
  unsigned activeSends = 0;
  bool cleanupPending = false;
  bool replacing = false;
  std::optional<uint32_t> repeatingId;

  wpi::util::mutex receivesMutex;
  std::condition_variable_any receiveChanged;
  wpi::util::SmallDenseMap<uint32_t, std::thread::id> readers;
  uint64_t sequence = 0;
  wpi::util::SmallDenseMap<uint32_t, Sample> receives;

  void MarkClosed() {
    std::scoped_lock lock{receivesMutex};
    closed = true;
    receiveChanged.notify_all();
  }

  // Exactly one sender takes responsibility for a deferred close, including
  // when a later write supersedes a timer whose stop was rejected.
  bool EndSend() {
    --activeSends;
    return activeSends == 0 && std::exchange(cleanupPending, false);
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
  int32_t replyApiId = -1;

  // A raw send has no handle. If accepted, it supersedes the previous owner.
  bool Send(int32_t* status, const std::shared_ptr<CANStorage>& can = {},
            bool replace = false,
            wpi::util::function_ref<void()> onScheduled = {}) const;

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
  struct Frame {
    std::shared_ptr<CANStorage> owner;
    bool busy = false;
  };

  wpi::util::mutex mutex;
  std::condition_variable_any changed;
  wpi::util::SmallDenseMap<uint32_t, Frame> frames;

  bool Busy(uint32_t id) const {
    auto it = frames.find(id);
    return it != frames.end() && it->second.busy;
  }

  // Only the dispatch that reserved this ID may finish it. A rejected request
  // leaves the previous timer (including its replacement slot) intact.
  void Finish(uint32_t id, bool accepted,
              const std::shared_ptr<CANStorage>& owner = {}) {
    auto& frame = frames[id];
    if (accepted) {
      if (frame.owner && frame.owner->repeatingId == id) {
        frame.owner->repeatingId.reset();
      }
      frame.owner = owner;
    }
    if (frame.owner) {
      frame.busy = false;
    } else {
      frames.erase(id);
    }
  }

  void PrepareReset(std::vector<std::shared_ptr<CANStorage>>& retry) {
    std::scoped_lock lock{mutex};
    changed.notify_all();
    // A rejected stop leaves its closed owner in the frame map only. Claim
    // each such owner once, unless a send is already responsible for it.
    for (auto& [id, frame] : frames) {
      auto& owner = frame.owner;
      if (owner && !owner->activeSends &&
          std::exchange(owner->cleanupPending, false)) {
        retry.push_back(owner);
      }
    }
  }

  bool Drain(std::unique_lock<wpi::util::mutex>& lock, CANStorage& can) {
    if (can.activeSends && can::IsInMessageCallback()) {
      // A callback cannot wait for the send that invoked it. The last
      // dispatch will finish cleanup, including any newly accepted timer.
      can.cleanupPending = true;
      return false;
    }
    changed.wait(lock, [&] { return !can.activeSends; });
    return true;
  }

  void Close(const std::shared_ptr<CANStorage>& can) {
    std::unique_lock lock{mutex};
    changed.notify_all();
    if (!Drain(lock, *can)) {
      return;
    }

    // Once sends drain a closed handle cannot acquire more timers. Snapshot
    // the IDs so a failed stop doesn't prevent cleanup of the other frames.
    wpi::util::SmallVector<uint32_t, 4> owned;
    for (const auto& [id, frame] : frames) {
      if (frame.owner == can) {
        owned.push_back(id);
      }
    }
    bool rejected = false;
    for (auto id : owned) {
      // A stop callback may have replaced another frame.
      auto it = frames.find(id);
      if (it == frames.end() || it->second.owner != can) {
        continue;
      }
      it->second.busy = true;
      lock.unlock();
      HAL_CANMessage message{};
      int32_t status = 0;
      SendRequest stop{can->busId, id, &message,
                       HAL_CAN_SEND_PERIOD_STOP_REPEATING};
      bool stopped = stop.Dispatch(&status);
      if (!stopped) {
        // Retry a transient rejection once while the ID is still reserved.
        status = 0;
        stopped = stop.Dispatch(&status);
      }
      lock.lock();
      Finish(id, stopped);
      rejected |= !stopped;
      changed.notify_all();
      if (!Drain(lock, *can)) {
        return;
      }
    }
    if (rejected &&
        std::any_of(frames.begin(), frames.end(),
                    [&](const auto& e) { return e.second.owner == can; })) {
      // A later replacement or reset will resume cleanup. Keep the allocation
      // until the backend has actually relinquished every timer.
      can->cleanupPending = true;
      return;
    }
    lock.unlock();
    if (auto onClosed = std::move(can->onClosed)) {
      onClosed();
    }
  }
};

// A send reserves its target and, when switching repeating packets, the
// previous ID as well. Keep copies of the owners, never pointers into the
// frame map, as other dispatches can grow the map during a callback.
struct SendOperation {
  BusSends& bus;
  const std::shared_ptr<CANStorage>& sender;
  const SendRequest& request;
  bool replace;

  std::shared_ptr<CANStorage> previous{};
  std::optional<uint32_t> stop{};
  bool stopped = false;
  bool accepted = false;

  bool Begin(int32_t* status) {
    std::unique_lock lock{bus.mutex};
    for (;;) {
      if (sender && sender->closed) {
        *status = HAL_HANDLE_ERROR;
        return false;
      }
      bool switchBusy =
          replace && (sender->replacing ||
                      (sender->repeatingId && bus.Busy(*sender->repeatingId)));
      if (!bus.Busy(request.id) && !switchBusy) {
        break;
      }
      // A callback cannot wait for a dispatch that needs it to return.
      if (can::IsInMessageCallback()) {
        *status = HAL_INCOMPATIBLE_STATE;
        return false;
      }
      bus.changed.wait(lock);
    }

    auto& target = bus.frames[request.id];
    target.busy = true;
    if (target.owner && target.owner != sender) {
      previous = target.owner;
      ++previous->activeSends;
    }
    if (sender) {
      ++sender->activeSends;
    }
    if (replace) {
      sender->replacing = true;
      if (sender->repeatingId && *sender->repeatingId != request.id) {
        stop = sender->repeatingId;
        bus.frames[*stop].busy = true;
      }
    }
    return true;
  }

  void Finish() {
    std::unique_lock lock{bus.mutex};
    if (stop) {
      bus.Finish(*stop, stopped);
    }
    bus.Finish(request.id, accepted, request.periodMs > 0 ? sender : nullptr);
    if (replace) {
      if (accepted) {
        sender->repeatingId = request.id;
      }
      sender->replacing = false;
    }
    bool closePrevious = previous && previous->EndSend();
    bool closeSender = sender && sender->EndSend();
    lock.unlock();
    bus.changed.notify_all();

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
  HAL_CANHandle Allocate(int32_t busId, uint32_t baseId, int32_t* status,
                         std::function<void()> onClosed) {
    auto can = std::make_shared<CANStorage>();
    can->busId = busId;
    can->baseId = baseId;
    std::scoped_lock lock{m_mutex};
    // A stop callback must not start a new device during CAN reset.
    if (onClosed && m_activeResets) {
      *status = HAL_HANDLE_ERROR;
      return HAL_INVALID_HANDLE;
    }
    can->onClosed = std::move(onClosed);
    // A delayed caller must never resolve to a new allocation. Use the full
    // 24-bit identifier space and don't rewind it on simulation resets.
    if (!isHandleType(m_nextHandle, HAL_HandleEnum::CAN)) {
      *status = HAL_NO_AVAILABLE_RESOURCES;
      return HAL_INVALID_HANDLE;
    }
    *status = 0;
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

  void Free(HAL_CANHandle handle) {
    std::shared_ptr<CANStorage> can;
    {
      std::scoped_lock lock{m_mutex};
      auto it = m_handles.find(handle);
      if (it == m_handles.end()) {
        return;
      }
      can = std::move(it->second);
      can->MarkClosed();
      m_handles.erase(it);
    }
    sends[can->busId].Close(can);
  }

  void ResetHandles() override {
    ++m_activeResets;
    wpi::util::scope_exit finish{[this] { --m_activeResets; }};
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
  std::atomic<int> m_activeResets{0};
  HAL_CANHandle m_nextHandle = createHandle(0, HAL_HandleEnum::CAN, 0);
  std::unordered_map<HAL_CANHandle, std::shared_ptr<CANStorage>> m_handles;
};

CANHandles* canHandles;

bool SendRequest::Send(int32_t* status, const std::shared_ptr<CANStorage>& can,
                       bool replace,
                       wpi::util::function_ref<void()> onScheduled) const {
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
    if (replyApiId >= 0) {
      // A previous sender can leave a reply while we wait for this ID.
      // Read once per request, even when both replies share a timestamp.
      HAL_CANReceiveMessage pending{};
      HAL_CAN_ReceiveMessage(busId, can->MessageId(replyApiId), &pending,
                             status);
      if (*status != 0 && *status != HAL_ERR_CANSessionMux_MessageNotFound) {
        return false;
      }
    }
    if (op.stop) {
      HAL_CANMessage empty{};
      op.stopped = SendRequest{busId, *op.stop, &empty,
                               HAL_CAN_SEND_PERIOD_STOP_REPEATING}
                       .Dispatch(status);
    }
    if ((!op.stop || op.stopped) && (!can || !can->closed)) {
      *status = 0;
      op.accepted = Dispatch(status);
      if (op.accepted && onScheduled) {
        onScheduled();
      }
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
  // Reserve this ID before assigning the sequence. Otherwise a delayed
  // reader can consume the newer of two equal-timestamp packets with an
  // older sequence. Nested reads on this thread share the reservation.
  std::unique_lock lock{can->receivesMutex};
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

HAL_CANHandle wpi::hal::can::InitializeCAN(int32_t busId,
                                           HAL_CANManufacturer manufacturer,
                                           int32_t deviceId,
                                           HAL_CANDeviceType deviceType,
                                           int32_t* status,
                                           std::function<void()> onClosed) {
  wpi::hal::init::CheckInit();
  if (busId < 0 || busId >= NUM_CAN_BUSES) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return HAL_INVALID_HANDLE;
  }
  uint32_t baseId = ((static_cast<uint32_t>(deviceType) & 0x1f) << 24) |
                    ((static_cast<uint32_t>(manufacturer) & 0xff) << 16) |
                    (deviceId & 0x3f);
  return canHandles->Allocate(busId, baseId, status, std::move(onClosed));
}

bool wpi::hal::can::IsOpen(HAL_CANHandle handle) {
  int32_t status = 0;
  return canHandles->Get(handle, &status) != nullptr;
}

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
                                   bool remote, int64_t* sendTime,
                                   int32_t replyApiId) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return false;
  }
  auto id = can->MessageId(apiId);
  if (remote) {
    id |= HAL_CAN_IS_FRAME_REMOTE;
  }
  SendRequest request{can->busId, id, message, periodMs, sendTime};
  request.replyApiId = replyApiId;
  return request.Send(status, can);
}

bool wpi::hal::can::ReplaceRepeatingPacket(
    HAL_CANHandle handle, int32_t apiId, const HAL_CANMessage* message,
    int32_t periodMs, int32_t* status,
    wpi::util::function_ref<void()> onScheduled) {
  auto can = canHandles->Get(handle, status);
  if (!can) {
    return false;
  }
  return SendRequest{can->busId, can->MessageId(apiId), message, periodMs}.Send(
      status, can, true, onScheduled);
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
  return can::InitializeCAN(busId, manufacturer, deviceId, deviceType, status,
                            {});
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
