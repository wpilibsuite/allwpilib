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
#include <format>
#include <limits>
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
#include "wpi/hal/simulation/SimDeviceData.h"
#include "wpi/util/mutex.hpp"
#include "wpi/util/scope"

using namespace wpi::hal;

namespace {

// FIRST A301 frame IDs from REVLib CANA301Frames.h (a2491c62).
constexpr uint32_t VELOCITY_SETPOINT_ID = 0x02030000;
constexpr uint32_t DUTY_CYCLE_SETPOINT_ID = 0x02030080;
constexpr uint32_t RELATIVE_POSITION_SETPOINT_ID = 0x02030100;
constexpr uint32_t CURRENT_SETPOINT_ID = 0x02030180;
constexpr uint32_t ABSOLUTE_POSITION_SETPOINT_ID = 0x02030200;
constexpr uint32_t CLEAR_FAULTS_ID = 0x02031b80;
constexpr uint32_t SET_RELATIVE_ENCODER_POSITION_ID = 0x02032800;
constexpr uint32_t SET_ABSOLUTE_ENCODER_POSITION_ID = 0x02032840;
constexpr uint32_t RESET_SAFE_PARAMETERS_RESPONSE_ID = 0x02033040;
constexpr uint32_t COMPLETE_FACTORY_RESET_RESPONSE_ID = 0x02033080;
constexpr uint32_t RESET_SAFE_PARAMETERS_ID = 0x02033440;
constexpr uint32_t COMPLETE_FACTORY_RESET_ID = 0x02033480;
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
constexpr std::array<int32_t, 4> DEFAULT_STATUS_PERIODS_MS{10, 50, 20, 20};

constexpr std::array<uint32_t, 5> CONTROL_IDS{
    DUTY_CYCLE_SETPOINT_ID, VELOCITY_SETPOINT_ID, RELATIVE_POSITION_SETPOINT_ID,
    CURRENT_SETPOINT_ID, ABSOLUTE_POSITION_SETPOINT_ID};

constexpr int32_t ApiId(uint32_t frameId) {
  return (frameId >> 6) & 0x3ff;
}

struct A301Obj {
  std::binary_semaphore configuration{1};
  HAL_CANHandle canHandle = HAL_INVALID_HANDLE;
  int32_t busId;
  int32_t deviceId;
  std::string allocationLocation;
  bool simulateConfiguration = false;
  std::atomic<bool> simulatedInverted{false};
  std::atomic<double> throttle{0.0};
  std::array<std::atomic<int32_t>, DEFAULT_STATUS_PERIODS_MS.size()>
      statusPeriods;

  A301Obj() { ResetStatusPeriods(); }

  void ResetStatusPeriods() {
    for (size_t i = 0; i < statusPeriods.size(); ++i) {
      statusPeriods[i] = DEFAULT_STATUS_PERIODS_MS[i];
    }
  }

  // Reuse the CAN allocation ID, which is never recycled, even on reset.
  HAL_A301Handle Handle() const {
    return createHandle(0, HAL_HandleEnum::A301, 0) | (canHandle & 0xffffff);
  }

  bool BeginConfiguration(int32_t* status) {
    // A synchronous callback cannot wait for the transaction that invoked it.
    if (!can::IsInMessageCallback()) {
      configuration.acquire();
    } else if (!configuration.try_acquire()) {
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
  // Match REVLib's per-device simulation name. CAN-backed simulators can
  // disable local A301 simulation before opening the controller.
  bool simulateConfiguration = HALSIM_IsSimDeviceEnabled(
      std::format("A301 [{},{}]", busId, deviceId).c_str());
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
  a301->simulateConfiguration = simulateConfiguration;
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

using Clock = std::chrono::steady_clock;

// Systemcore keeps a single unread frame per bus and full CAN ID. A newer
// reply can replace an unread one. If the slot refills during a read, use
// the latest available sample, even when simulated time is paused and
// timestamps tie. Leave the supplied sample unchanged if nothing newer
// is available. Omit it to discard replies under the send reservation.
int32_t ReadAvailable(HAL_CANHandle handle, int32_t apiId,
                      Clock::time_point deadline,
                      HAL_CANReceiveMessage* latest = nullptr) {
  do {
    HAL_CANReceiveMessage message{};
    int32_t status = 0;
    HAL_ReadCANPacketNew(handle, apiId, &message, &status);
    if (status == HAL_ERR_CANSessionMux_MessageNotFound) {
      return 0;
    }
    if (status != 0) {
      return status;
    }
    if (latest && message.timeStamp >= latest->timeStamp) {
      *latest = message;
    }
  } while (Clock::now() < deadline);
  return HAL_CAN_TIMEOUT;
}

// The caller holds the configuration slot through applying the result.
// A301 replies carry no transaction ID. Systemcore timestamps host receipt,
// so an old reply received after a later send can look like a new one.
// Counting expected replies would discard fresh data after loss or overwrite.
template <size_t Size>
HAL_CANReceiveMessage WriteAndReadPacket(
    A301Obj& a301, uint32_t writeId, const HAL_CANMessage& request,
    uint32_t readId, int32_t* status, int32_t timeoutMs,
    int32_t maxRetries = MAX_READ_RETRIES,
    Clock::time_point* replyDeadline = nullptr) {
  bool rtr = (writeId & HAL_CAN_IS_FRAME_REMOTE) != 0;
  const auto deadline = Clock::now() + std::chrono::milliseconds{timeoutMs};
  for (int32_t retry = 0; retry <= maxRetries; ++retry) {
    int64_t sendTime = -1;
    can::WriteCANPacket(
        a301.canHandle, ApiId(writeId), &request, HAL_CAN_SEND_PERIOD_NO_REPEAT,
        status, rtr, &sendTime, [&] {
          // The ID reservation and earlier attempts may have used the budget.
          auto now = Clock::now();
          if (now >= deadline) {
            return HAL_CAN_TIMEOUT;
          }
          auto drainDeadline =
              now + std::chrono::milliseconds{DEFAULT_READ_TIMEOUT_MS};
          return ReadAvailable(a301.canHandle, ApiId(readId),
                               std::min(deadline, drainDeadline));
        });
    if (sendTime == -1 || *status == HAL_HANDLE_ERROR) {
      return {};
    }
    if (*status != 0) {
      continue;
    }

    // Space retries over the remaining budget. Give an arriving reply the
    // full deadline to drain any newer packets with the same CAN ID.
    auto now = Clock::now();
    auto retryAt = now + (deadline - now) / (maxRetries - retry + 1);
    HAL_CANReceiveMessage message{};
    message.timeStamp = -1;  // A paused clock can start at zero.
    while (true) {
      *status =
          ReadAvailable(a301.canHandle, ApiId(readId), deadline, &message);
      if (*status != 0) {
        return {};
      }
      if (message.timeStamp >= sendTime) {
        if (message.message.dataSize != Size) {
          *status = HAL_ERR_CANSessionMux_InvalidBuffer;
          return {};
        }
        if (replyDeadline) {
          *replyDeadline = deadline;
        }
        return message;
      }
      if (Clock::now() >= retryAt) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    *status = HAL_CAN_TIMEOUT;
  }
  return {};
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
  bool rtr = (requestId & HAL_CAN_IS_FRAME_REMOTE) != 0;
  if (rtr) {
    request.dataSize = Size;
  }
  auto response = WriteAndReadPacket<Size>(
      a301, requestId, request, responseId, status,
      rtr ? DEFAULT_READ_TIMEOUT_MS * (MAX_READ_RETRIES + 1)
          : CONFIGURATION_READ_TIMEOUT_MS);
  std::array<uint8_t, Size> data{};
  std::memcpy(data.data(), response.message.data, Size);
  return data;
}

void ResetParameters(HAL_A301Handle handle, uint32_t requestId,
                     uint32_t responseId, uint16_t magic, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301 || !a301->BeginConfiguration(status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] { a301->configuration.release(); }};
  if (a301->simulateConfiguration) {
    a301->simulatedInverted = false;
  } else {
    HAL_CANMessage request{};
    request.dataSize = 2;
    request.data[0] = magic & 0xff;
    request.data[1] = magic >> 8;
    // A lost acknowledgement may mean the controller has already reset
    // and changed CAN IDs. Never repeat a reset automatically.
    auto response =
        WriteAndReadPacket<1>(*a301, requestId, request, responseId, status,
                              CONFIGURATION_READ_TIMEOUT_MS, 0);
    if (*status != 0) {
      return;
    }
    // The controller rejects resets while enabled or running.
    if (response.message.data[0] != 0) {
      *status = HAL_INCOMPATIBLE_STATE;
      return;
    }
  }
  a301->ResetStatusPeriods();
}

// Validate the unsigned wire value before narrowing it or changing the
// freshness window for the last good sample.
int32_t DecodeStatusPeriod(const uint8_t* data, int32_t* status) {
  uint32_t periodMs = LoadU32LE(data);
  if (periodMs > MAX_STATUS_PERIOD_MS) {
    *status = HAL_ERR_CANSessionMux_InvalidBuffer;
    return 0;
  }
  return periodMs;
}

int32_t QueryStatusPeriod(A301Obj& a301, int32_t frameIndex, int32_t* status,
                          int32_t timeoutMs, int32_t maxRetries,
                          Clock::time_point* replyDeadline = nullptr) {
  auto response = WriteAndReadPacket<4>(
      a301, GET_STATUS_0_PERIOD_ID + frameIndex * API_STRIDE, {},
      GET_STATUS_0_PERIOD_RESPONSE_ID + frameIndex * API_STRIDE, status,
      timeoutMs, maxRetries, replyDeadline);
  return *status == 0 ? DecodeStatusPeriod(response.message.data, status) : 0;
}

int32_t DecodePeriodAck(const HAL_CANMessage& ack, int32_t* status) {
  if (ack.dataSize != 5) {
    *status = HAL_ERR_CANSessionMux_InvalidBuffer;
    return 0;
  }
  if (ack.data[0] != 0) {
    *status = MakeError(HAL_INCOMPATIBLE_STATE,
                        "A301 rejected the status frame period");
    return 0;
  }
  return DecodeStatusPeriod(ack.data + 1, status);
}

int32_t ReadStatusPeriod(A301Obj& a301, int32_t frameIndex, int32_t* status,
                         bool startup = false) {
  if (!a301.BeginConfiguration(status)) {
    return 0;
  }
  wpi::util::scope_exit finish{[&] { a301.configuration.release(); }};
  if (a301.simulateConfiguration) {
    return a301.statusPeriods[frameIndex];
  }
  int32_t period = QueryStatusPeriod(
      a301, frameIndex, status,
      startup ? INITIAL_PERIOD_TIMEOUT_MS : CONFIGURATION_READ_TIMEOUT_MS,
      startup ? 0 : MAX_READ_RETRIES);
  if (*status == 0) {
    a301.statusPeriods[frameIndex] = period;
  }
  return period;
}

bool ValidStatusPacket(HAL_A301PeriodicFrame frame,
                       const HAL_CANMessage& packet) {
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
}

int32_t ReadPeriodicMessage(A301Obj& a301, HAL_A301PeriodicFrame frame,
                            int32_t periodMs, HAL_CANReceiveMessage* message) {
  int64_t timeoutMs = std::max<int64_t>(static_cast<int64_t>(periodMs * 2.1),
                                        MINIMUM_PERIODIC_TIMEOUT_MS);
  auto valid = [frame](const HAL_CANMessage& packet) {
    return ValidStatusPacket(frame, packet);
  };
  int32_t status = 0;
  can::ReadCANPacketTimeout(a301.canHandle, ApiId(STATUS_IDS[frame]), message,
                            timeoutMs, valid, &status);
  // Keep the cached value and timestamp, even with the simulation clock paused.
  if (periodMs == 0 && status == 0) {
    return HAL_CAN_TIMEOUT;
  }
  return status;
}

std::array<uint8_t, 8> ReadPeriodicPacket(A301Obj& a301,
                                          HAL_A301PeriodicFrame frame,
                                          int64_t* timestamp, int32_t* status) {
  std::array<uint8_t, 8> data{};
  HAL_CANReceiveMessage message{};
  *status =
      ReadPeriodicMessage(a301, frame, a301.statusPeriods[frame], &message);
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
  // Bits 6 and 7 select status 0 through 3. Listen for all four in one
  // stream because the controller can disable each frame independently.
  constexpr uint32_t STATUS_FRAME_MASK = 0xc0;
  constexpr uint32_t STATUS_FILTER_MASK = ~(STATUS_FRAME_MASK | DEVICE_ID_MASK);
  HAL_CANStreamHandle stream = HAL_CAN_OpenStreamSession(
      busId, STATUS_0_ID, STATUS_FILTER_MASK, 1, status);
  if (*status != 0) {
    return -1;
  }
  // Simulation has no stream until an open-stream callback is registered.
  if (stream == HAL_INVALID_HANDLE) {
    *status = HAL_ERR_CANSessionMux_MessageNotFound;
    return -1;
  }

  // The only enabled frame may retain its maximum period across a reopen.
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
        (message.messageId & STATUS_FILTER_MASK) == STATUS_0_ID) {
      int32_t deviceId = message.messageId & DEVICE_ID_MASK;
      auto frame = static_cast<HAL_A301PeriodicFrame>(
          (message.messageId & STATUS_FRAME_MASK) / API_STRIDE);
      if (HAL_CheckA301DeviceId(deviceId) &&
          ValidStatusPacket(frame, message.message.message)) {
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
  // Keep the handle usable if the initial send fails. A scheduled timer
  // will retry, and a later setpoint can start a timer if none was installed.
  bool scheduled = can::ReplaceRepeatingPacket(
      a301->canHandle, ApiId(DUTY_CYCLE_SETPOINT_ID), &zero, CONTROL_PERIOD_MS,
      status);
  if (*status == HAL_HANDLE_ERROR) {
    return HAL_INVALID_HANDLE;
  }
  if (!scheduled && *status == 0) {
    *status = HAL_INCOMPATIBLE_STATE;
  }

  // Closing a host handle doesn't reset the controller or stop its status
  // broadcasts. Probe every period on every open, even after a timeout.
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

HAL_Bool HAL_IsA301Connected(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  for (size_t i = 0; i < STATUS_IDS.size(); ++i) {
    int32_t periodMs = a301->statusPeriods[i];
    if (periodMs == 0) {
      continue;
    }
    HAL_CANReceiveMessage message{};
    int32_t readStatus = ReadPeriodicMessage(
        *a301, static_cast<HAL_A301PeriodicFrame>(i), periodMs, &message);
    if (readStatus == 0) {
      return true;
    }
    if (readStatus == HAL_HANDLE_ERROR) {
      *status = readStatus;
      return false;
    }
  }
  return false;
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
  // Serialize simulated writes and resets through the local cache update.
  if (a301->simulateConfiguration && !a301->BeginConfiguration(status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] {
    if (a301->simulateConfiguration) {
      a301->configuration.release();
    }
  }};
  HAL_WriteCANPacket(a301->canHandle, ApiId(SET_INVERTED_ID), &message, status);
  if (a301->simulateConfiguration && *status == 0) {
    a301->simulatedInverted = inverted != 0;
  }
}

HAL_Bool HAL_GetA301Inverted(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  if (a301->simulateConfiguration) {
    return a301->simulatedInverted;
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

void HAL_ResetA301SafeParameters(HAL_A301Handle handle, int32_t* status) {
  ResetParameters(handle, RESET_SAFE_PARAMETERS_ID,
                  RESET_SAFE_PARAMETERS_RESPONSE_ID, 0x8dc4, status);
}

void HAL_CompleteA301FactoryReset(HAL_A301Handle handle, int32_t* status) {
  ResetParameters(handle, COMPLETE_FACTORY_RESET_ID,
                  COMPLETE_FACTORY_RESET_RESPONSE_ID, 0x742d, status);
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
  wpi::util::scope_exit finish{[&] { a301->configuration.release(); }};
  if (a301->simulateConfiguration) {
    a301->statusPeriods[frameIndex] = periodMs;
    return;
  }
  HAL_CANMessage request{};
  request.dataSize = 4;
  StoreU32LE(request.data, periodMs);
  uint32_t responseId =
      SET_STATUS_0_PERIOD_RESPONSE_ID + frameIndex * API_STRIDE;
  // Keep the existing 500 ms interval between writes. Unlike GETs, a SET
  // can take over 100 ms to acknowledge on hardware.
  auto response = WriteAndReadPacket<5>(
      *a301, SET_STATUS_0_PERIOD_ID + frameIndex * API_STRIDE, request,
      responseId, status,
      CONFIGURATION_READ_TIMEOUT_MS * (MAX_READ_RETRIES + 1));
  if (*status != 0) {
    return;
  }
  int32_t effective = DecodePeriodAck(response.message, status);
  if (*status != 0) {
    return;
  }
  if (effective != periodMs) {
    // The controller may adjust a period, but this could also be a late
    // success from a previous write. Check the distinct GET response ID
    // once under the same lock before changing the freshness window.
    Clock::time_point deadline;
    int32_t actual = QueryStatusPeriod(
        *a301, frameIndex, status, CONFIGURATION_READ_TIMEOUT_MS, 0, &deadline);
    if (*status != 0) {
      return;
    }
    // A rejection can arrive on the SET ID while GET is in flight. In
    // that case the unchanged period would confirm the old success.
    // Use the rest of the GET timeout for this check.
    *status =
        ReadAvailable(a301->canHandle, ApiId(responseId), deadline, &response);
    if (*status != 0) {
      return;
    }
    effective = DecodePeriodAck(response.message, status);
    if (*status != 0) {
      return;
    }
    if (actual != periodMs && actual != effective) {
      *status = MakeError(HAL_INCOMPATIBLE_STATE,
                          "A301 status period disagrees with readback");
      return;
    }
    effective = actual;
  }
  a301->statusPeriods[frameIndex] = effective;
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
