// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/A301.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <semaphore>
#include <string>
#include <thread>
#include <unordered_map>

#include "CANAPIInternal.hpp"
#include "HALInitializer.hpp"
#include "wpi/hal/CANAPI.h"
#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/Ports.h"
#include "wpi/hal/handles/HandlesInternal.hpp"
#include "wpi/util/mutex.hpp"
#include "wpi/util/scope"

using namespace wpi::hal;

namespace {

// FIRST A301 frame IDs from REVLib CANA301Frames.h (ac6c5356).
constexpr uint32_t kVelocitySetpointId = 0x02030000;
constexpr uint32_t kDutyCycleSetpointId = 0x02030080;
constexpr uint32_t kRelativePositionSetpointId = 0x02030100;
constexpr uint32_t kCurrentSetpointId = 0x02030180;
constexpr uint32_t kAbsolutePositionSetpointId = 0x02030200;
constexpr uint32_t kClearFaultsId = 0x02031b80;
constexpr uint32_t kSetRelativeEncoderPositionId = 0x02032800;
constexpr uint32_t kSetAbsoluteEncoderPositionId = 0x02032840;
constexpr uint32_t kGetFirmwareVersionId = 0x02033800;
constexpr uint32_t kGetStatus0PeriodResponseId = 0x02034000;
constexpr uint32_t kGetStatus0PeriodId = 0x02034400;
constexpr uint32_t kSetStatus0PeriodResponseId = 0x02034800;
constexpr uint32_t kSetStatus0PeriodId = 0x02034c00;
constexpr uint32_t kGetIdleModeResponseId = 0x02035000;
constexpr uint32_t kGetInvertedResponseId = 0x02035040;
constexpr uint32_t kGetContinuousInputResponseId = 0x02035080;
constexpr uint32_t kGetAbsoluteRangeOffsetResponseId = 0x020350c0;
constexpr uint32_t kGetIdleModeId = 0x02035400;
constexpr uint32_t kGetInvertedId = 0x02035440;
constexpr uint32_t kGetContinuousInputId = 0x02035480;
constexpr uint32_t kGetAbsoluteRangeOffsetId = 0x020354c0;
constexpr uint32_t kSetIdleModeId = 0x02035c00;
constexpr uint32_t kSetInvertedId = 0x02035c40;
constexpr uint32_t kSetContinuousInputId = 0x02035c80;
constexpr uint32_t kSetAbsoluteRangeOffsetId = 0x02035cc0;
constexpr uint32_t kStatus0Id = 0x0203b800;
constexpr uint32_t kStatus1Id = 0x0203b840;
constexpr uint32_t kStatus2Id = 0x0203b880;
constexpr uint32_t kStatus3Id = 0x0203b8c0;

// The low six bits of each extended frame ID hold the device ID.
constexpr uint32_t kApiStride = 1u << 6;
constexpr std::array<uint32_t, 4> kStatusIds{kStatus0Id, kStatus1Id, kStatus2Id,
                                             kStatus3Id};

constexpr int32_t kControlPeriodMs = 20;
constexpr int32_t kDefaultReadTimeoutMs = 20;
// Limit startup delay when a controller isn't responding to period queries.
constexpr int32_t kInitialPeriodTimeoutMs = 5;
constexpr int32_t kConfigurationReadTimeoutMs = 500;
constexpr int32_t kMaxReadRetries = 5;
constexpr int32_t kMinimumPeriodicTimeoutMs = 500;
constexpr int32_t kMaxStatusPeriodMs = 1000;
constexpr int32_t kFirstMotioncoreBus = 5;

constexpr std::array<uint32_t, 5> kControlIds{
    kDutyCycleSetpointId, kVelocitySetpointId, kRelativePositionSetpointId,
    kCurrentSetpointId, kAbsolutePositionSetpointId};

constexpr int32_t ApiId(uint32_t frameId) {
  return (frameId >> 6) & 0x3ff;
}

struct A301Obj {
  HAL_CANHandle canHandle = HAL_INVALID_HANDLE;
  int32_t busId;
  int32_t deviceId;
  std::string allocationLocation;
  std::atomic<double> throttle{0.0};
  std::array<std::atomic<int32_t>, 4> statusPeriods{10, 50, 20, 20};
  // A configuration request owns the reply slot through any period cache
  // update. A callback cannot wait for a transaction that needs it to return.
  std::binary_semaphore configuration{1};

  bool BeginConfiguration(int32_t* status) {
    if (!can::IsInMessageCallback()) {
      configuration.acquire();
    } else if (!configuration.try_acquire()) {
      *status = HAL_INCOMPATIBLE_STATE;
      return false;
    }
    return true;
  }
};

// A call can be suspended between Java's closed check and the JNI lookup.
// Use all 24 bits below the type as an allocation ID. Never recycle an ID,
// even across simulation resets, so a delayed call cannot hit another motor.
class A301Handles final : public HandleBase {
 public:
  HAL_A301Handle Allocate(int32_t busId, int32_t deviceId,
                          const char* allocationLocation,
                          std::shared_ptr<A301Obj>& a301, int32_t* status) {
    std::scoped_lock lock{m_mutex};
    for (const auto& [handle, entry] : m_handles) {
      const auto& device = *entry.device;
      if (device.busId == busId && device.deviceId == deviceId) {
        *status =
            MakeErrorPreviouslyAllocated(HAL_RESOURCE_IS_ALLOCATED, "A301",
                                         deviceId, device.allocationLocation);
        return HAL_INVALID_HANDLE;
      }
    }
    // A reset can run a send callback after taking the A301 snapshot but
    // before resetting CAN. A new controller would lose its CAN handle.
    if (IsResettingHandles()) {
      *status = HAL_HANDLE_ERROR;
      return HAL_INVALID_HANDLE;
    }
    if (!isHandleType(m_nextHandle, HAL_HandleEnum::A301)) {
      *status = HAL_NO_AVAILABLE_RESOURCES;
      return HAL_INVALID_HANDLE;
    }
    // Publish the CAN handle and the allocation together. Initializing the
    // handle does not send frames or invoke callbacks.
    a301 = std::make_shared<A301Obj>();
    a301->canHandle = HAL_InitializeCAN(busId, HAL_CAN_MAN_FIRST, deviceId,
                                        HAL_CAN_DEV_MOTOR_CONTROLLER, status);
    if (*status != 0) {
      return HAL_INVALID_HANDLE;
    }
    a301->busId = busId;
    a301->deviceId = deviceId;
    a301->allocationLocation = allocationLocation ? allocationLocation : "";
    auto handle = m_nextHandle++;
    m_handles.emplace(handle, Entry{a301});
    return handle;
  }

  bool FinishInitialization(HAL_A301Handle handle) {
    std::scoped_lock lock{m_mutex};
    auto it = m_handles.find(handle);
    if (it == m_handles.end() || it->second.state != State::kInitializing) {
      return false;
    }
    it->second.state = State::kOpen;
    return true;
  }

  std::shared_ptr<A301Obj> Get(HAL_A301Handle handle) {
    std::scoped_lock lock{m_mutex};
    auto it = m_handles.find(handle);
    if (it == m_handles.end() || it->second.state != State::kOpen) {
      return nullptr;
    }
    return it->second.device;
  }

  void Free(HAL_A301Handle handle) {
    HAL_CANHandle canHandle;
    {
      std::scoped_lock lock{m_mutex};
      auto it = m_handles.find(handle);
      if (it == m_handles.end() || it->second.state == State::kClosing) {
        return;
      }
      it->second.state = State::kClosing;
      canHandle = it->second.device->canHandle;
    }
    // A close from a CAN callback can finish after Free returns. Keep the
    // bus/device pair reserved until the last send and timer stop complete.
    can::CleanCAN(canHandle, [this, handle] { Release(handle); });
  }

  void ResetHandles() override {
    // Let CAN wake writers on every bus before any stop callback runs.
    std::scoped_lock lock{m_mutex};
    for (auto& [handle, entry] : m_handles) {
      entry.state = State::kClosing;
      can::PrepareForReset(entry.device->canHandle,
                           [this, handle] { Release(handle); });
    }
  }

 private:
  void Release(HAL_A301Handle handle) {
    std::scoped_lock lock{m_mutex};
    m_handles.erase(handle);
  }

  enum class State { kInitializing, kOpen, kClosing };
  struct Entry {
    std::shared_ptr<A301Obj> device;
    State state = State::kInitializing;
  };

  wpi::util::mutex m_mutex;
  HAL_A301Handle m_nextHandle = createHandle(0, HAL_HandleEnum::A301, 0);
  std::unordered_map<HAL_A301Handle, Entry> m_handles;
};

A301Handles* gA301Handles;

std::shared_ptr<A301Obj> GetA301(HAL_A301Handle handle, int32_t* status) {
  auto a301 = gA301Handles->Get(handle);
  *status = a301 ? 0 : HAL_HANDLE_ERROR;
  return a301;
}

void StoreU32LE(uint8_t* data, uint32_t value) {
  data[0] = value;
  data[1] = value >> 8;
  data[2] = value >> 16;
  data[3] = value >> 24;
}

uint16_t LoadU16LE(const uint8_t* data) {
  return static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8);
}

uint32_t LoadU32LE(const uint8_t* data) {
  return static_cast<uint32_t>(data[0]) |
         (static_cast<uint32_t>(data[1]) << 8) |
         (static_cast<uint32_t>(data[2]) << 16) |
         (static_cast<uint32_t>(data[3]) << 24);
}

bool FitsFloat(double value) {
  return std::isfinite(value) &&
         std::abs(value) <= std::numeric_limits<float>::max();
}

void StoreFloatLE(uint8_t* data, double value) {
  StoreU32LE(data, std::bit_cast<uint32_t>(static_cast<float>(value)));
}

double LoadFloatLE(const uint8_t* data) {
  return std::bit_cast<float>(LoadU32LE(data));
}

int32_t ReadPacket(const A301Obj& a301, uint32_t id,
                   HAL_CANReceiveMessage& message) {
  int32_t status = 0;
  HAL_ReadCANPacketNew(a301.canHandle, ApiId(id), &message, &status);
  return status;
}

void SetEncoderPosition(HAL_A301Handle handle, uint32_t id, double position,
                        int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  if (!FitsFloat(position)) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  HAL_CANMessage message{};
  message.dataSize = 4;
  StoreFloatLE(message.data, position);
  HAL_WriteCANPacket(a301->canHandle, ApiId(id), &message, status);
}

// Systemcore consumes the pending frame on read. Some simulation backends
// keep returning it, so probe once more before sending the request. An empty
// receive slot lets us recognize a new, identical reply in the same clock tick.
std::optional<HAL_CANReceiveMessage> DrainReply(const A301Obj& a301,
                                                uint32_t id, int32_t* status) {
  HAL_CANReceiveMessage pending{};
  *status = ReadPacket(a301, id, pending);
  if (*status != 0) {
    return std::nullopt;
  }
  HAL_CANReceiveMessage cached{};
  *status = ReadPacket(a301, id, cached);
  if (*status != 0) {
    return std::nullopt;
  }
  return cached;
}

// Even a malformed cached reply should be ignored until a new one arrives.
// A paused simulation can deliver different data at the same timestamp.
bool SameReply(const HAL_CANReceiveMessage& a, const HAL_CANReceiveMessage& b) {
  auto size = a.message.dataSize;
  return a.timeStamp == b.timeStamp && size == b.message.dataSize &&
         size <= sizeof(a.message.data) &&
         std::memcmp(a.message.data, b.message.data, size) == 0;
}

// The caller holds the configuration slot until it has applied the reply.
template <size_t Size>
std::array<uint8_t, Size> WriteAndReadPacket(
    const A301Obj& a301, uint32_t writeId, const HAL_CANMessage& request,
    uint32_t readId, int32_t* status,
    int32_t readTimeoutMs = kConfigurationReadTimeoutMs,
    int32_t maxRetries = kMaxReadRetries) {
  std::array<uint8_t, Size> data{};
  auto cached = DrainReply(a301, readId, status);
  if (*status != 0 && *status != HAL_ERR_CANSessionMux_MessageNotFound) {
    return data;
  }

  bool rtr = (writeId & HAL_CAN_IS_FRAME_REMOTE) != 0;
  int32_t lastSendStatus = 0;
  for (int32_t retry = 0; retry <= maxRetries; ++retry) {
    int64_t sendTime = 0;
    can::WriteCANPacket(a301.canHandle, ApiId(writeId), &request,
                        HAL_CAN_SEND_PERIOD_NO_REPEAT, &lastSendStatus, rtr,
                        &sendTime);
    if (lastSendStatus == HAL_HANDLE_ERROR) {
      *status = HAL_HANDLE_ERROR;
      return data;
    }
    if (lastSendStatus != 0) {
      continue;
    }

    for (int32_t elapsed = 0; elapsed <= readTimeoutMs; ++elapsed) {
      HAL_CANReceiveMessage message{};
      int32_t readStatus = ReadPacket(a301, readId, message);
      if (readStatus != 0 &&
          readStatus != HAL_ERR_CANSessionMux_MessageNotFound) {
        *status = readStatus;
        return data;
      }
      if (readStatus == HAL_ERR_CANSessionMux_MessageNotFound) {
        cached.reset();
      } else if (message.timeStamp >= sendTime &&
                 (!cached || !SameReply(*cached, message))) {
        if (message.message.dataSize != data.size()) {
          *status = HAL_ERR_CANSessionMux_InvalidBuffer;
          return data;
        }
        std::memcpy(data.data(), message.message.data, data.size());
        *status = 0;
        return data;
      }
      if (elapsed != readTimeoutMs) {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
      }
    }
  }

  *status = lastSendStatus != 0 ? lastSendStatus : HAL_CAN_TIMEOUT;
  return data;
}

template <size_t Size>
std::array<uint8_t, Size> ReadConfiguration(A301Obj& a301, uint32_t requestId,
                                            uint32_t responseId,
                                            int32_t* status) {
  if (!a301.BeginConfiguration(status)) {
    return {};
  }
  wpi::util::scope_exit finish{[&] { a301.configuration.release(); }};
  HAL_CANMessage request{};
  if (requestId & HAL_CAN_IS_FRAME_REMOTE) {
    request.dataSize = Size;
    return WriteAndReadPacket<Size>(a301, requestId, request, responseId,
                                    status, kDefaultReadTimeoutMs);
  }
  return WriteAndReadPacket<Size>(a301, requestId, request, responseId, status);
}

// Validate the unsigned wire value before narrowing it or changing the
// freshness window for the last good sample.
int32_t CacheStatusPeriod(A301Obj& a301, int32_t frameIndex,
                          const uint8_t* data, int32_t* status) {
  uint32_t periodMs = LoadU32LE(data);
  if (periodMs > kMaxStatusPeriodMs) {
    *status = HAL_ERR_CANSessionMux_InvalidBuffer;
    return 0;
  }
  a301.statusPeriods[frameIndex] = periodMs;
  return periodMs;
}

int32_t ReadStatusPeriod(A301Obj& a301, int32_t frameIndex, int32_t* status,
                         int32_t timeoutMs = kConfigurationReadTimeoutMs,
                         int32_t maxRetries = kMaxReadRetries) {
  if (!a301.BeginConfiguration(status)) {
    return 0;
  }
  wpi::util::scope_exit finish{[&] { a301.configuration.release(); }};
  auto response = WriteAndReadPacket<4>(
      a301, kGetStatus0PeriodId + frameIndex * kApiStride, {},
      kGetStatus0PeriodResponseId + frameIndex * kApiStride, status, timeoutMs,
      maxRetries);
  if (*status != 0) {
    return 0;
  }
  return CacheStatusPeriod(a301, frameIndex, response.data(), status);
}

std::array<uint8_t, 8> ReadPeriodicPacket(A301Obj& a301,
                                          HAL_A301PeriodicFrame frame,
                                          int64_t* timestamp, int32_t* status) {
  std::array<uint8_t, 8> data{};
  HAL_CANReceiveMessage message{};
  int32_t periodMs = a301.statusPeriods[frame];
  int64_t timeoutMs = std::max<int64_t>(static_cast<int64_t>(periodMs * 2.1),
                                        kMinimumPeriodicTimeoutMs);
  can::ReadCANPacketTimeout(a301.canHandle, ApiId(kStatusIds[frame]), &message,
                            timeoutMs, data.size(), status);
  if (*status == 0 || *status == HAL_CAN_TIMEOUT) {
    *timestamp = message.timeStamp;
    std::memcpy(data.data(), message.message.data, data.size());
  }
  return data;
}

HAL_Bool Bit(uint8_t value, int bit) {
  return (value >> bit) & 1;
}

}  // namespace

namespace wpi::hal::init {
void InitializeA301() {
  static A301Handles handles;
  gA301Handles = &handles;
}
}  // namespace wpi::hal::init

extern "C" {

int32_t HAL_DetectA301DeviceId(int32_t busId, int32_t* status) {
  wpi::hal::init::CheckInit();
  *status = 0;
  if (busId < 0 || busId >= HAL_GetNumCanBuses()) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return -1;
  }

  constexpr uint32_t kDeviceIdMask = 0x3f;
  constexpr uint32_t kAllExceptDeviceIdMask = ~kDeviceIdMask;
  HAL_CANStreamHandle stream = HAL_CAN_OpenStreamSession(
      busId, kStatus0Id, kAllExceptDeviceIdMask, 1, status);
  if (*status != 0) {
    return -1;
  }
  // Simulation has no stream until an open-stream callback is registered.
  if (stream == HAL_INVALID_HANDLE) {
    *status = HAL_ERR_CANSessionMux_MessageNotFound;
    return -1;
  }

  // Status 0 can retain its maximum period across a controller reopen.
  auto deadline = std::chrono::steady_clock::now() +
                  std::chrono::milliseconds{kMaxStatusPeriodMs};
  int32_t lastStatus = HAL_ERR_CANSessionMux_MessageNotFound;
  while (true) {
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
    bool finalPoll = std::chrono::steady_clock::now() >= deadline;
    HAL_CANStreamMessage message{};
    uint32_t messagesRead = 0;
    int32_t readStatus = 0;
    HAL_CAN_ReadStreamSession(stream, &message, 1, &messagesRead, &readStatus);
    if ((readStatus == 0 ||
         readStatus == HAL_ERR_CANSessionMux_SessionOverrun) &&
        messagesRead == 1 &&
        (message.messageId & kAllExceptDeviceIdMask) == kStatus0Id &&
        message.message.message.dataSize == 8) {
      int32_t deviceId = message.messageId & kDeviceIdMask;
      if (HAL_CheckA301DeviceId(deviceId)) {
        HAL_CAN_CloseStreamSession(stream);
        return deviceId;
      }
    }
    lastStatus =
        readStatus != 0 ? readStatus : HAL_ERR_CANSessionMux_MessageNotFound;
    if (finalPoll) {
      break;
    }
  }

  HAL_CAN_CloseStreamSession(stream);
  *status = lastStatus;
  return -1;
}

HAL_A301Handle HAL_InitializeA301(int32_t busId, int32_t deviceId,
                                  const char* allocationLocation,
                                  int32_t* status) {
  wpi::hal::init::CheckInit();
  *status = 0;

  if (busId >= kFirstMotioncoreBus) {
    int32_t detectStatus = 0;
    int32_t detectedId = HAL_DetectA301DeviceId(busId, &detectStatus);
    if (detectStatus == 0) {
      deviceId = detectedId;
    }
  }

  if (busId < 0 || busId >= HAL_GetNumCanBuses() ||
      !HAL_CheckA301DeviceId(deviceId)) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return HAL_INVALID_HANDLE;
  }

  // Register before starting the timer so reset can cancel an in-progress open.
  std::shared_ptr<A301Obj> a301;
  auto handle =
      gA301Handles->Allocate(busId, deviceId, allocationLocation, a301, status);
  if (handle == HAL_INVALID_HANDLE) {
    return HAL_INVALID_HANDLE;
  }
  wpi::util::scope_exit cleanup{[handle] { gA301Handles->Free(handle); }};
  // Clear stale control modes before commanding zero. A stop can report
  // the last transmit error even after removing the timer, so retry once.
  for (auto id : kControlIds) {
    HAL_StopCANPacketRepeating(a301->canHandle, ApiId(id), status);
    if (*status != 0) {
      HAL_StopCANPacketRepeating(a301->canHandle, ApiId(id), status);
      if (*status != 0) {
        return HAL_INVALID_HANDLE;
      }
    }
  }

  HAL_CANMessage zero{};
  zero.dataSize = 8;
  if (!can::ReplaceRepeatingPacket(a301->canHandle, ApiId(kDutyCycleSetpointId),
                                   &zero, kControlPeriodMs, status) ||
      *status < 0) {
    return HAL_INVALID_HANDLE;
  }

  // A reopened controller may still be using previously configured periods.
  // Keep the defaults for frames that don't respond during startup.
  for (int32_t i = 0; i < static_cast<int32_t>(a301->statusPeriods.size());
       ++i) {
    int32_t periodStatus = 0;
    ReadStatusPeriod(*a301, i, &periodStatus, kInitialPeriodTimeoutMs, 0);
    if (periodStatus == HAL_HANDLE_ERROR) {
      *status = HAL_HANDLE_ERROR;
      return HAL_INVALID_HANDLE;
    }
  }

  if (!gA301Handles->FinishInitialization(handle)) {
    *status = HAL_HANDLE_ERROR;
    return HAL_INVALID_HANDLE;
  }
  cleanup.release();
  return handle;
}

void HAL_FreeA301(HAL_A301Handle handle) {
  gA301Handles->Free(handle);
}

HAL_Bool HAL_CheckA301DeviceId(int32_t deviceId) {
  return deviceId >= HAL_A301_MIN_DEVICE_ID &&
         deviceId <= HAL_A301_MAX_DEVICE_ID;
}

int32_t HAL_GetA301BusId(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  return a301 ? a301->busId : -1;
}

int32_t HAL_GetA301DeviceId(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  return a301 ? a301->deviceId : -1;
}

void HAL_GetA301FirmwareVersion(HAL_A301Handle handle,
                                HAL_A301FirmwareVersion* version,
                                int32_t* status) {
  if (!version) {
    *status = HAL_NULL_PARAMETER;
    return;
  }
  *version = {};
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }

  auto data = ReadConfiguration<8>(
      *a301, kGetFirmwareVersionId | HAL_CAN_IS_FRAME_REMOTE,
      kGetFirmwareVersionId, status);
  version->major = data[0];
  version->minor = data[1];
  version->patch = (static_cast<uint16_t>(data[2]) << 8) | data[3];
  version->prerelease = data[4];
  version->hardwareRevision = data[5];
  version->raw = (static_cast<uint32_t>(version->major) << 24) |
                 (static_cast<uint32_t>(version->minor) << 16) | version->patch;
}

void HAL_GetA301PeriodicStatus0(HAL_A301Handle handle,
                                HAL_A301PeriodicStatus0* frame,
                                int32_t* status) {
  if (!frame) {
    *status = HAL_NULL_PARAMETER;
    return;
  }
  *frame = {};
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }

  auto data =
      ReadPeriodicPacket(*a301, HAL_A301_STATUS_0, &frame->timestamp, status);
  int16_t appliedOutput = static_cast<int16_t>(LoadU16LE(data.data()));
  uint16_t voltage = static_cast<uint16_t>(data[2]) |
                     (static_cast<uint16_t>(data[3] & 0x0f) << 8);
  uint16_t current = static_cast<uint16_t>(data[3] >> 4) |
                     (static_cast<uint16_t>(data[4]) << 4);
  frame->appliedOutput = appliedOutput * 3.082369457075716e-05;
  frame->voltage = voltage * 0.0073260073260073;
  frame->current = current * 0.0366300366300366;
  frame->motorTemperature = data[5];
  frame->primaryHeartbeatLock = data[6] & 0x01;
  frame->gearboxRPM = static_cast<HAL_A301GearboxRPM>((data[6] >> 1) & 0x0f);
}

void HAL_GetA301PeriodicStatus1(HAL_A301Handle handle,
                                HAL_A301PeriodicStatus1* frame,
                                int32_t* status) {
  if (!frame) {
    *status = HAL_NULL_PARAMETER;
    return;
  }
  *frame = {};
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }

  auto data =
      ReadPeriodicPacket(*a301, HAL_A301_STATUS_1, &frame->timestamp, status);
  frame->otherFault = Bit(data[0], 0);
  frame->motorTypeFault = Bit(data[0], 1);
  frame->sensorFault = Bit(data[0], 2);
  frame->canFault = Bit(data[0], 3);
  frame->temperatureFault = Bit(data[0], 4);
  frame->drvFault = Bit(data[0], 5);
  frame->escEepromFault = Bit(data[0], 6);
  frame->firmwareFault = Bit(data[0], 7);
  frame->motorStartupFault = Bit(data[1], 0);
  frame->overvoltageWarning = Bit(data[1], 6);
  frame->motorLoopSpeedWarning = Bit(data[1], 7);
  frame->brownoutWarning = Bit(data[2], 0);
  frame->overcurrentWarning = Bit(data[2], 1);
  frame->escEepromWarning = Bit(data[2], 2);
  frame->extEepromWarning = Bit(data[2], 3);
  frame->sensorWarning = Bit(data[2], 4);
  frame->stallWarning = Bit(data[2], 5);
  frame->hasResetWarning = Bit(data[2], 6);
  frame->otherWarning = Bit(data[2], 7);
  frame->otherStickyFault = Bit(data[3], 0);
  frame->motorTypeStickyFault = Bit(data[3], 1);
  frame->sensorStickyFault = Bit(data[3], 2);
  frame->canStickyFault = Bit(data[3], 3);
  frame->temperatureStickyFault = Bit(data[3], 4);
  frame->drvStickyFault = Bit(data[3], 5);
  frame->escEepromStickyFault = Bit(data[3], 6);
  frame->firmwareStickyFault = Bit(data[3], 7);
  frame->motorStartupStickyFault = Bit(data[4], 0);
  frame->overvoltageStickyWarning = Bit(data[4], 6);
  frame->motorLoopSpeedStickyWarning = Bit(data[4], 7);
  frame->brownoutStickyWarning = Bit(data[5], 0);
  frame->overcurrentStickyWarning = Bit(data[5], 1);
  frame->escEepromStickyWarning = Bit(data[5], 2);
  frame->extEepromStickyWarning = Bit(data[5], 3);
  frame->sensorStickyWarning = Bit(data[5], 4);
  frame->stallStickyWarning = Bit(data[5], 5);
  frame->hasResetStickyWarning = Bit(data[5], 6);
  frame->otherStickyWarning = Bit(data[5], 7);
  frame->isFollower = Bit(data[6], 0);
  frame->configGeneration = (data[6] >> 1) & 0x0f;
}

void HAL_GetA301PeriodicStatus2(HAL_A301Handle handle,
                                HAL_A301PeriodicStatus2* frame,
                                int32_t* status) {
  if (!frame) {
    *status = HAL_NULL_PARAMETER;
    return;
  }
  *frame = {};
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }

  auto data =
      ReadPeriodicPacket(*a301, HAL_A301_STATUS_2, &frame->timestamp, status);
  frame->encoderVelocity = LoadFloatLE(data.data());
  frame->relativeEncoderPosition = LoadFloatLE(data.data() + 4);
}

void HAL_GetA301PeriodicStatus3(HAL_A301Handle handle,
                                HAL_A301PeriodicStatus3* frame,
                                int32_t* status) {
  if (!frame) {
    *status = HAL_NULL_PARAMETER;
    return;
  }
  *frame = {};
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }

  auto data =
      ReadPeriodicPacket(*a301, HAL_A301_STATUS_3, &frame->timestamp, status);
  frame->absoluteEncoderPosition = LoadFloatLE(data.data() + 4);
}

void HAL_SetA301RelativeEncoderPosition(HAL_A301Handle handle, double position,
                                        int32_t* status) {
  SetEncoderPosition(handle, kSetRelativeEncoderPositionId, position, status);
}

void HAL_SetA301AbsoluteEncoderPosition(HAL_A301Handle handle, double position,
                                        int32_t* status) {
  SetEncoderPosition(handle, kSetAbsoluteEncoderPositionId, position, status);
}

void HAL_SetA301Setpoint(HAL_A301Handle handle, double value,
                         HAL_A301ControlType controlType, double positionSpeed,
                         int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }

  auto controlIndex = static_cast<int32_t>(controlType);
  constexpr std::array<uint32_t, 6> kControlTypeIds{
      kDutyCycleSetpointId,        kVelocitySetpointId,
      kDutyCycleSetpointId,        kRelativePositionSetpointId,
      kAbsolutePositionSetpointId, kCurrentSetpointId};
  if (controlIndex < 0 ||
      controlIndex >= static_cast<int32_t>(kControlTypeIds.size())) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  if (controlType == HAL_A301_CONTROL_TYPE_VOLTAGE) {
    // A301 voltage commands use the duty-cycle API normalized to 12 V.
    value /= 12.0;
  }

  // Validate before stopping the current mode. A positive approach speed
  // that rounds to zero would request maximum speed on the controller.
  if (!FitsFloat(value) || !FitsFloat(positionSpeed) ||
      (positionSpeed > 0 && static_cast<float>(positionSpeed) == 0.0f)) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  uint32_t id = kControlTypeIds[controlIndex];
  HAL_CANMessage message{};
  message.dataSize = 8;
  StoreFloatLE(message.data, value);
  StoreFloatLE(message.data + 4, positionSpeed);
  can::ReplaceRepeatingPacket(a301->canHandle, ApiId(id), &message,
                              kControlPeriodMs, status, [&] {
                                if (id == kDutyCycleSetpointId) {
                                  a301->throttle = value;
                                }
                              });
}

double HAL_GetA301Throttle(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  return a301 ? a301->throttle.load() : 0.0;
}

void HAL_SetA301IdleMode(HAL_A301Handle handle, HAL_A301IdleMode idleMode,
                         int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  if (idleMode != HAL_A301_IDLE_MODE_COAST &&
      idleMode != HAL_A301_IDLE_MODE_BRAKE) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  HAL_CANMessage message{};
  message.dataSize = 4;
  StoreU32LE(message.data, static_cast<uint32_t>(idleMode));
  HAL_WriteCANPacket(a301->canHandle, ApiId(kSetIdleModeId), &message, status);
}

HAL_A301IdleMode HAL_GetA301IdleMode(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return HAL_A301_IDLE_MODE_COAST;
  }
  auto data = ReadConfiguration<4>(*a301, kGetIdleModeId,
                                   kGetIdleModeResponseId, status);
  return static_cast<HAL_A301IdleMode>(LoadU32LE(data.data()));
}

void HAL_SetA301AbsolutePositionContinuousInput(HAL_A301Handle handle,
                                                HAL_Bool enabled,
                                                int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  HAL_CANMessage message{};
  message.dataSize = 1;
  message.data[0] = enabled != 0;
  HAL_WriteCANPacket(a301->canHandle, ApiId(kSetContinuousInputId), &message,
                     status);
}

HAL_Bool HAL_GetA301AbsolutePositionContinuousInput(HAL_A301Handle handle,
                                                    int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  auto data = ReadConfiguration<1>(*a301, kGetContinuousInputId,
                                   kGetContinuousInputResponseId, status);
  return data[0] & 1;
}

void HAL_SetA301AbsoluteEncoderRangeOffset(HAL_A301Handle handle, double offset,
                                           int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  if (!std::isfinite(offset) || offset < -0.5 || offset > 0.5) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  HAL_CANMessage message{};
  message.dataSize = 4;
  StoreFloatLE(message.data, offset);
  HAL_WriteCANPacket(a301->canHandle, ApiId(kSetAbsoluteRangeOffsetId),
                     &message, status);
}

double HAL_GetA301AbsoluteEncoderRangeOffset(HAL_A301Handle handle,
                                             int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return 0.0;
  }
  auto data = ReadConfiguration<4>(*a301, kGetAbsoluteRangeOffsetId,
                                   kGetAbsoluteRangeOffsetResponseId, status);
  return LoadFloatLE(data.data());
}

void HAL_SetA301Inverted(HAL_A301Handle handle, HAL_Bool inverted,
                         int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  HAL_CANMessage message{};
  message.dataSize = 1;
  message.data[0] = inverted != 0;
  HAL_WriteCANPacket(a301->canHandle, ApiId(kSetInvertedId), &message, status);
}

HAL_Bool HAL_GetA301Inverted(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  auto data = ReadConfiguration<1>(*a301, kGetInvertedId,
                                   kGetInvertedResponseId, status);
  return data[0] & 1;
}

void HAL_ClearA301Faults(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  HAL_CANMessage message{};
  HAL_WriteCANPacket(a301->canHandle, ApiId(kClearFaultsId), &message, status);
}

void HAL_SetA301StatusFramePeriod(HAL_A301Handle handle,
                                  HAL_A301PeriodicFrame frame, int32_t periodMs,
                                  int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  auto frameIndex = static_cast<int32_t>(frame);
  if (frameIndex < 0 ||
      frameIndex >= static_cast<int32_t>(a301->statusPeriods.size()) ||
      periodMs < 0) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  periodMs = std::min(periodMs, kMaxStatusPeriodMs);

  if (!a301->BeginConfiguration(status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] { a301->configuration.release(); }};
  HAL_CANMessage request{};
  request.dataSize = 4;
  StoreU32LE(request.data, periodMs);
  auto response = WriteAndReadPacket<5>(
      *a301, kSetStatus0PeriodId + frameIndex * kApiStride, request,
      kSetStatus0PeriodResponseId + frameIndex * kApiStride, status);
  if (*status != 0) {
    return;
  }
  if (response[0] != 0) {
    *status = MakeError(HAL_INCOMPATIBLE_STATE,
                        "A301 rejected the status frame period");
    return;
  }

  CacheStatusPeriod(*a301, frameIndex, response.data() + 1, status);
}

int32_t HAL_GetA301StatusFramePeriod(HAL_A301Handle handle,
                                     HAL_A301PeriodicFrame frame,
                                     int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return 0;
  }
  auto frameIndex = static_cast<int32_t>(frame);
  if (frameIndex < 0 ||
      frameIndex >= static_cast<int32_t>(a301->statusPeriods.size())) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return 0;
  }

  return ReadStatusPeriod(*a301, frameIndex, status);
}

}  // extern "C"
