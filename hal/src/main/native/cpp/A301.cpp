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
#include <map>
#include <memory>
#include <mutex>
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
constexpr uint32_t VELOCITY_SETPOINT_ID = 0x02030000;
constexpr uint32_t DUTY_CYCLE_SETPOINT_ID = 0x02030080;
constexpr uint32_t RELATIVE_POSITION_SETPOINT_ID = 0x02030100;
constexpr uint32_t CURRENT_SETPOINT_ID = 0x02030180;
constexpr uint32_t ABSOLUTE_POSITION_SETPOINT_ID = 0x02030200;
constexpr uint32_t CLEAR_FAULTS_ID = 0x02031b80;
constexpr uint32_t SET_RELATIVE_ENCODER_POSITION_ID = 0x02032800;
constexpr uint32_t SET_ABSOLUTE_ENCODER_POSITION_ID = 0x02032840;
constexpr uint32_t GET_FIRMWARE_VERSION_ID = 0x02033800;
constexpr uint32_t GET_STATUS_0_PERIOD_RESPONSE_ID = 0x02034000;
constexpr uint32_t GET_STATUS_0_PERIOD_ID = 0x02034400;
constexpr uint32_t SET_STATUS_0_PERIOD_RESPONSE_ID = 0x02034800;
constexpr uint32_t SET_STATUS_0_PERIOD_ID = 0x02034c00;
constexpr uint32_t GET_IDLE_MODE_RESPONSE_ID = 0x02035000;
constexpr uint32_t GET_INVERTED_RESPONSE_ID = 0x02035040;
constexpr uint32_t GET_CONTINUOUS_INPUT_RESPONSE_ID = 0x02035080;
constexpr uint32_t GET_ABSOLUTE_RANGE_OFFSET_RESPONSE_ID = 0x020350c0;
constexpr uint32_t GET_IDLE_MODE_ID = 0x02035400;
constexpr uint32_t GET_INVERTED_ID = 0x02035440;
constexpr uint32_t GET_CONTINUOUS_INPUT_ID = 0x02035480;
constexpr uint32_t GET_ABSOLUTE_RANGE_OFFSET_ID = 0x020354c0;
constexpr uint32_t SET_IDLE_MODE_ID = 0x02035c00;
constexpr uint32_t SET_INVERTED_ID = 0x02035c40;
constexpr uint32_t SET_CONTINUOUS_INPUT_ID = 0x02035c80;
constexpr uint32_t SET_ABSOLUTE_RANGE_OFFSET_ID = 0x02035cc0;
constexpr uint32_t STATUS_0_ID = 0x0203b800;
constexpr uint32_t STATUS_1_ID = 0x0203b840;
constexpr uint32_t STATUS_2_ID = 0x0203b880;
constexpr uint32_t STATUS_3_ID = 0x0203b8c0;

// The low six bits of each extended frame ID hold the device ID.
constexpr uint32_t API_STRIDE = 1u << 6;
constexpr std::array<uint32_t, 4> STATUS_IDS{STATUS_0_ID, STATUS_1_ID,
                                             STATUS_2_ID, STATUS_3_ID};

constexpr int32_t CONTROL_PERIOD_MS = 20;
constexpr int32_t DEFAULT_READ_TIMEOUT_MS = 20;
// Limit startup delay when a controller isn't responding to period queries.
constexpr int32_t INITIAL_PERIOD_TIMEOUT_MS = 5;
constexpr int32_t CONFIGURATION_READ_TIMEOUT_MS = 500;
constexpr int32_t MAX_READ_RETRIES = 5;
constexpr int32_t MINIMUM_PERIODIC_TIMEOUT_MS = 500;
constexpr int32_t MAX_STATUS_PERIOD_MS = 1000;
constexpr int32_t FIRST_MOTIONCORE_BUS = 5;

constexpr std::array<uint32_t, 5> CONTROL_IDS{
    DUTY_CYCLE_SETPOINT_ID, VELOCITY_SETPOINT_ID, RELATIVE_POSITION_SETPOINT_ID,
    CURRENT_SETPOINT_ID, ABSOLUTE_POSITION_SETPOINT_ID};

constexpr int32_t ApiId(uint32_t frameId) {
  return (frameId >> 6) & 0x3ff;
}

// A CAN reply belongs to a physical device, even if its handle was closed
// and reopened while the reply was in flight. Keep the slot and counts
// together so an old transaction cannot race its replacement.
struct Configuration {
  std::binary_semaphore slot{1};
  struct Replies {
    int pending = 0;
    bool recovering = false;
    std::chrono::steady_clock::time_point resyncAfter{};
  };
  std::unordered_map<uint32_t, Replies> replies;
};

struct A301Obj {
  std::shared_ptr<Configuration> configuration;
  HAL_CANHandle canHandle = HAL_INVALID_HANDLE;
  int32_t busId;
  int32_t deviceId;
  std::string allocationLocation;
  std::atomic<double> throttle{0.0};
  std::array<std::atomic<int32_t>, 4> statusPeriods{10, 50, 20, 20};

  // Reuse the CAN allocation ID, which is never recycled, even on reset.
  HAL_A301Handle Handle() const {
    return createHandle(0, HAL_HandleEnum::A301, 0) | (canHandle & 0xffffff);
  }

  bool BeginConfiguration(int32_t* status, bool wait = true) {
    // An old receive callback may be waiting for a reopen to complete.
    // Neither callbacks nor optional startup probes may wait on that slot.
    if (wait && !can::IsInMessageCallback()) {
      configuration->slot.acquire();
    } else if (!configuration->slot.try_acquire()) {
      *status = HAL_INCOMPATIBLE_STATE;
      return false;
    }
    return true;
  }
};

// Reserve a bus/device pair through the last timer stop, including a close
// requested by a send callback. CAN owns handle invalidation and reset.
struct DeviceRegistry {
  wpi::util::mutex mutex;
  uint64_t resetCount = 0;
  std::map<std::pair<int32_t, int32_t>, std::shared_ptr<Configuration>>
      configurations;
  std::unordered_map<HAL_A301Handle, std::shared_ptr<A301Obj>> devices;
};

DeviceRegistry& GetDeviceRegistry() {
  // An A301 can be constructed before main in another translation unit.
  static DeviceRegistry registry;
  return registry;
}

std::shared_ptr<A301Obj> AllocateA301(int32_t busId, int32_t deviceId,
                                      const char* allocationLocation,
                                      int32_t* status) {
  auto& registry = GetDeviceRegistry();
  std::scoped_lock lock{registry.mutex};
  for (const auto& [handle, device] : registry.devices) {
    if (device->busId == busId && device->deviceId == deviceId) {
      *status =
          MakeErrorPreviouslyAllocated(HAL_RESOURCE_IS_ALLOCATED, "A301",
                                       deviceId, device->allocationLocation);
      return nullptr;
    }
  }
  auto a301 = std::make_shared<A301Obj>();
  a301->busId = busId;
  a301->deviceId = deviceId;
  a301->allocationLocation = allocationLocation ? allocationLocation : "";
  a301->canHandle = can::InitializeCAN(busId, HAL_CAN_MAN_FIRST, deviceId,
                                       HAL_CAN_DEV_MOTOR_CONTROLLER, status,
                                       [a301, &registry] {
                                         std::scoped_lock lock{registry.mutex};
                                         registry.devices.erase(a301->Handle());
                                       });
  if (a301->canHandle == HAL_INVALID_HANDLE) {
    return nullptr;
  }

  // The first allocation after CAN reset starts fresh, even if other HAL
  // resources are still resetting. In-flight calls retain their old slots.
  auto resetCount = can::GetResetCount();
  if (registry.resetCount != resetCount) {
    registry.configurations.clear();
    registry.resetCount = resetCount;
  }
  auto& config = registry.configurations[{busId, deviceId}];
  if (!config) {
    config = std::make_shared<Configuration>();
  }
  a301->configuration = config;
  registry.devices.emplace(a301->Handle(), a301);
  return a301;
}

std::shared_ptr<A301Obj> GetA301(HAL_A301Handle handle, int32_t* status) {
  auto& registry = GetDeviceRegistry();
  std::scoped_lock lock{registry.mutex};
  auto it = registry.devices.find(handle);
  if (it == registry.devices.end() || !can::IsOpen(it->second->canHandle)) {
    *status = HAL_HANDLE_ERROR;
    return nullptr;
  }
  *status = 0;
  return it->second;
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

bool ValidRangeOffset(double offset) {
  return offset >= -0.5 && offset <= 0.5;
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

// Run under the request ID reservation. Each successful read consumes one
// packet, even if its timestamp and payload match the previous packet.
// Only an empty queue establishes a boundary for a new same-tick reply.
int32_t DrainReplies(HAL_CANHandle handle, int32_t apiId, int& older,
                     int& current) {
  constexpr int MAX_READS = 128;
  for (int i = 0; i < MAX_READS; ++i) {
    HAL_CANReceiveMessage pending{};
    int32_t status = 0;
    HAL_ReadCANPacketNew(handle, apiId, &pending, &status);
    if (status == HAL_ERR_CANSessionMux_MessageNotFound) {
      return 0;
    }
    if (status != 0) {
      return status;
    }
    if (older) {
      --older;
    } else if (current) {
      --current;
    }
  }
  return HAL_CAN_TIMEOUT;
}

// The caller holds the configuration slot until it has applied the reply.
template <size_t Size>
std::array<uint8_t, Size> WriteAndReadPacket(A301Obj& a301, uint32_t writeId,
                                             const HAL_CANMessage& request,
                                             uint32_t readId, int32_t* status,
                                             bool startup = false) {
  std::array<uint8_t, Size> data{};
  bool rtr = (writeId & HAL_CAN_IS_FRAME_REMOTE) != 0;
  // Replies have no transaction ID. In FIFO order the first outstanding
  // replies belong to earlier calls, even if received after this send.
  // Retries within this call all ask for the same thing.
  auto& replies = a301.configuration->replies[readId];
  auto& older = replies.pending;
  // A single timeout followed by a successful retry can still leave a
  // reply in flight. Allow recovery after an unanswered startup probe,
  // a failed attempt to catch up, or an exhausted retry budget.
  using Clock = std::chrono::steady_clock;
  constexpr auto quiet =
      std::chrono::milliseconds{CONFIGURATION_READ_TIMEOUT_MS};
  if (older && (startup || replies.recovering) &&
      Clock::now() >= replies.resyncAfter) {
    older = 0;
  }
  if (older && startup) {
    // Reopening before a startup probe has settled must not stack up
    // additional unanswered probes or block startup for a full timeout.
    *status = HAL_CAN_TIMEOUT;
    return data;
  }
  if (older > MAX_READ_RETRIES) {
    std::this_thread::sleep_until(replies.resyncAfter);
    older = 0;
  }
  bool hadPending = older != 0;
  int current = 0;
  wpi::util::scope_exit finish{[&] {
    older += current;
    if (current) {
      replies.recovering = hadPending || *status != 0;
      replies.resyncAfter = Clock::now() + quiet;
    }
  }};
  int32_t readTimeoutMs =
      rtr ? DEFAULT_READ_TIMEOUT_MS : CONFIGURATION_READ_TIMEOUT_MS;
  if (startup) {
    readTimeoutMs = INITIAL_PERIOD_TIMEOUT_MS;
  }
  int32_t maxRetries = startup ? 0 : MAX_READ_RETRIES;
  for (int32_t retry = 0; retry <= maxRetries; ++retry) {
    int64_t sendTime = -1;
    can::WriteCANPacket(
        a301.canHandle, ApiId(writeId), &request, HAL_CAN_SEND_PERIOD_NO_REPEAT,
        status, rtr, &sendTime, [&] {
          return DrainReplies(a301.canHandle, ApiId(readId), older, current);
        });
    if (sendTime == -1) {
      return data;
    }
    if (*status == HAL_HANDLE_ERROR) {
      // Closing the handle during dispatch can leave a reply in flight.
      ++current;
      return data;
    }
    if (*status != 0) {
      continue;
    }
    ++current;

    bool discardedLast = false;
    for (int32_t elapsed = 0; elapsed <= readTimeoutMs; ++elapsed) {
      HAL_CANReceiveMessage message{};
      int32_t readStatus = 0;
      HAL_ReadCANPacketNew(a301.canHandle, ApiId(readId), &message,
                           &readStatus);
      if (readStatus != 0 &&
          readStatus != HAL_ERR_CANSessionMux_MessageNotFound) {
        *status = readStatus;
        return data;
      }
      if (readStatus == 0 && older) {
        --older;
        if (replies.recovering && !older) {
          discardedLast = true;
          replies.resyncAfter = Clock::now() + quiet;
        }
      } else if (readStatus == 0 && message.timeStamp < sendTime) {
        // A late reply to a retry cannot account for this attempt.
        current = std::max(1, current - 1);
      } else if (readStatus == 0) {
        --current;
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
    *status = HAL_CAN_TIMEOUT;
    // After discarding every possible old reply, the normal read timeout
    // can itself provide the quiet interval. Start the retry clean instead
    // of carrying a lost reply forward on every subsequent poll.
    if (discardedLast && retry < maxRetries) {
      std::this_thread::sleep_until(replies.resyncAfter);
      current = 0;
      hadPending = false;
    }
  }
  return data;
}

template <size_t Size>
std::array<uint8_t, Size> ReadConfiguration(A301Obj& a301, uint32_t requestId,
                                            uint32_t responseId,
                                            int32_t* status) {
  if (!a301.BeginConfiguration(status)) {
    return {};
  }
  wpi::util::scope_exit finish{[&] { a301.configuration->slot.release(); }};
  HAL_CANMessage request{};
  if (requestId & HAL_CAN_IS_FRAME_REMOTE) {
    request.dataSize = Size;
  }
  return WriteAndReadPacket<Size>(a301, requestId, request, responseId, status);
}

// Validate the unsigned wire value before narrowing it or changing the
// freshness window for the last good sample.
int32_t CacheStatusPeriod(A301Obj& a301, int32_t frameIndex,
                          const uint8_t* data, int32_t* status) {
  uint32_t periodMs = LoadU32LE(data);
  if (periodMs > MAX_STATUS_PERIOD_MS) {
    *status = HAL_ERR_CANSessionMux_InvalidBuffer;
    return 0;
  }
  a301.statusPeriods[frameIndex] = periodMs;
  return periodMs;
}

int32_t ReadStatusPeriod(A301Obj& a301, int32_t frameIndex, int32_t* status,
                         bool startup = false) {
  if (!a301.BeginConfiguration(status, !startup)) {
    return 0;
  }
  wpi::util::scope_exit finish{[&] { a301.configuration->slot.release(); }};
  auto response = WriteAndReadPacket<4>(
      a301, GET_STATUS_0_PERIOD_ID + frameIndex * API_STRIDE, {},
      GET_STATUS_0_PERIOD_RESPONSE_ID + frameIndex * API_STRIDE, status,
      startup);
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
                                        MINIMUM_PERIODIC_TIMEOUT_MS);
  auto valid = [frame](const HAL_CANMessage& packet) {
    if (packet.dataSize != 8) {
      return false;
    }
    // Status 2 carries velocity and relative position. The first word of
    // status 3 is reserved, followed by the absolute position.
    if (frame == HAL_A301_STATUS_2) {
      return std::isfinite(LoadFloatLE(packet.data)) &&
             std::isfinite(LoadFloatLE(packet.data + 4));
    }
    return frame != HAL_A301_STATUS_3 ||
           std::isfinite(LoadFloatLE(packet.data + 4));
  };
  can::ReadCANPacketTimeout(a301.canHandle, ApiId(STATUS_IDS[frame]), &message,
                            timeoutMs, valid, status);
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

extern "C" {

int32_t HAL_DetectA301DeviceId(int32_t busId, int32_t* status) {
  wpi::hal::init::CheckInit();
  *status = 0;
  if (busId < 0 || busId >= HAL_GetNumCanBuses()) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return -1;
  }

  constexpr uint32_t DEVICE_ID_MASK = 0x3f;
  constexpr uint32_t ALL_EXCEPT_DEVICE_ID_MASK = ~DEVICE_ID_MASK;
  HAL_CANStreamHandle stream = HAL_CAN_OpenStreamSession(
      busId, STATUS_0_ID, ALL_EXCEPT_DEVICE_ID_MASK, 1, status);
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
                  std::chrono::milliseconds{MAX_STATUS_PERIOD_MS};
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
        (message.messageId & ALL_EXCEPT_DEVICE_ID_MASK) == STATUS_0_ID &&
        message.message.message.dataSize == 8) {
      int32_t deviceId = message.messageId & DEVICE_ID_MASK;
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

  auto resetCount = can::GetResetCount();
  if (busId >= FIRST_MOTIONCORE_BUS) {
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

  auto a301 = AllocateA301(busId, deviceId, allocationLocation, status);
  if (!a301) {
    return HAL_INVALID_HANDLE;
  }
  wpi::util::scope_exit cleanup{[&] { HAL_CleanCAN(a301->canHandle); }};
  // Detection can span a reset before we have a CAN handle to invalidate.
  if (resetCount != can::GetResetCount()) {
    *status = HAL_HANDLE_ERROR;
    return HAL_INVALID_HANDLE;
  }
  // Clear stale control modes before commanding zero. A stop can report
  // the last transmit error even after removing the timer, so retry once.
  for (auto id : CONTROL_IDS) {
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
  if (!can::ReplaceRepeatingPacket(a301->canHandle,
                                   ApiId(DUTY_CYCLE_SETPOINT_ID), &zero,
                                   CONTROL_PERIOD_MS, status) ||
      *status < 0) {
    return HAL_INVALID_HANDLE;
  }

  // A reopened controller may still be using previously configured periods.
  // Keep the defaults for frames that don't respond during startup.
  for (int32_t i = 0; i < static_cast<int32_t>(a301->statusPeriods.size());
       ++i) {
    int32_t periodStatus = 0;
    ReadStatusPeriod(*a301, i, &periodStatus, true);
    if (periodStatus == HAL_HANDLE_ERROR) {
      *status = HAL_HANDLE_ERROR;
      return HAL_INVALID_HANDLE;
    }
  }

  if (!can::IsOpen(a301->canHandle)) {
    *status = HAL_HANDLE_ERROR;
    return HAL_INVALID_HANDLE;
  }
  cleanup.release();
  return a301->Handle();
}

void HAL_FreeA301(HAL_A301Handle handle) {
  int32_t status = 0;
  if (auto a301 = GetA301(handle, &status)) {
    HAL_CleanCAN(a301->canHandle);
  }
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
      *a301, GET_FIRMWARE_VERSION_ID | HAL_CAN_IS_FRAME_REMOTE,
      GET_FIRMWARE_VERSION_ID, status);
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
  SetEncoderPosition(handle, SET_RELATIVE_ENCODER_POSITION_ID, position,
                     status);
}

void HAL_SetA301AbsoluteEncoderPosition(HAL_A301Handle handle, double position,
                                        int32_t* status) {
  SetEncoderPosition(handle, SET_ABSOLUTE_ENCODER_POSITION_ID, position,
                     status);
}

void HAL_SetA301Setpoint(HAL_A301Handle handle, double value,
                         HAL_A301ControlType controlType, double positionSpeed,
                         int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }

  auto controlIndex = static_cast<int32_t>(controlType);
  constexpr std::array<uint32_t, 6> CONTROL_TYPE_IDS{
      DUTY_CYCLE_SETPOINT_ID,        VELOCITY_SETPOINT_ID,
      DUTY_CYCLE_SETPOINT_ID,        RELATIVE_POSITION_SETPOINT_ID,
      ABSOLUTE_POSITION_SETPOINT_ID, CURRENT_SETPOINT_ID};
  if (controlIndex < 0 ||
      controlIndex >= static_cast<int32_t>(CONTROL_TYPE_IDS.size())) {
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

  uint32_t id = CONTROL_TYPE_IDS[controlIndex];
  HAL_CANMessage message{};
  message.dataSize = 8;
  StoreFloatLE(message.data, value);
  StoreFloatLE(message.data + 4, positionSpeed);
  can::ReplaceRepeatingPacket(a301->canHandle, ApiId(id), &message,
                              CONTROL_PERIOD_MS, status, [&] {
                                if (id == DUTY_CYCLE_SETPOINT_ID) {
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
  HAL_WriteCANPacket(a301->canHandle, ApiId(SET_IDLE_MODE_ID), &message,
                     status);
}

HAL_A301IdleMode HAL_GetA301IdleMode(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return HAL_A301_IDLE_MODE_COAST;
  }
  auto data = ReadConfiguration<4>(*a301, GET_IDLE_MODE_ID,
                                   GET_IDLE_MODE_RESPONSE_ID, status);
  if (*status != 0) {
    return HAL_A301_IDLE_MODE_COAST;
  }
  uint32_t mode = LoadU32LE(data.data());
  if (mode != HAL_A301_IDLE_MODE_COAST && mode != HAL_A301_IDLE_MODE_BRAKE) {
    *status = HAL_ERR_CANSessionMux_InvalidBuffer;
    return HAL_A301_IDLE_MODE_COAST;
  }
  return static_cast<HAL_A301IdleMode>(mode);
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
  HAL_WriteCANPacket(a301->canHandle, ApiId(SET_CONTINUOUS_INPUT_ID), &message,
                     status);
}

HAL_Bool HAL_GetA301AbsolutePositionContinuousInput(HAL_A301Handle handle,
                                                    int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  auto data = ReadConfiguration<1>(*a301, GET_CONTINUOUS_INPUT_ID,
                                   GET_CONTINUOUS_INPUT_RESPONSE_ID, status);
  return data[0] & 1;
}

void HAL_SetA301AbsoluteEncoderRangeOffset(HAL_A301Handle handle, double offset,
                                           int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  if (!ValidRangeOffset(offset)) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  HAL_CANMessage message{};
  message.dataSize = 4;
  StoreFloatLE(message.data, offset);
  HAL_WriteCANPacket(a301->canHandle, ApiId(SET_ABSOLUTE_RANGE_OFFSET_ID),
                     &message, status);
}

double HAL_GetA301AbsoluteEncoderRangeOffset(HAL_A301Handle handle,
                                             int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return 0.0;
  }
  auto data =
      ReadConfiguration<4>(*a301, GET_ABSOLUTE_RANGE_OFFSET_ID,
                           GET_ABSOLUTE_RANGE_OFFSET_RESPONSE_ID, status);
  double offset = LoadFloatLE(data.data());
  if (!ValidRangeOffset(offset)) {
    *status = HAL_ERR_CANSessionMux_InvalidBuffer;
    return 0.0;
  }
  return offset;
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
  HAL_WriteCANPacket(a301->canHandle, ApiId(SET_INVERTED_ID), &message, status);
}

HAL_Bool HAL_GetA301Inverted(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  auto data = ReadConfiguration<1>(*a301, GET_INVERTED_ID,
                                   GET_INVERTED_RESPONSE_ID, status);
  return data[0] & 1;
}

void HAL_ClearA301Faults(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return;
  }
  HAL_CANMessage message{};
  HAL_WriteCANPacket(a301->canHandle, ApiId(CLEAR_FAULTS_ID), &message, status);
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
  periodMs = std::min(periodMs, MAX_STATUS_PERIOD_MS);

  if (!a301->BeginConfiguration(status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] { a301->configuration->slot.release(); }};
  HAL_CANMessage request{};
  request.dataSize = 4;
  StoreU32LE(request.data, periodMs);
  auto response = WriteAndReadPacket<5>(
      *a301, SET_STATUS_0_PERIOD_ID + frameIndex * API_STRIDE, request,
      SET_STATUS_0_PERIOD_RESPONSE_ID + frameIndex * API_STRIDE, status);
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
