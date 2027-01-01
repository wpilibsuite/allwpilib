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
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/hal/simulation/SimDeviceData.h"
#include "wpi/util/mutex.hpp"
#include "wpi/util/scope"
#include "wpi/util/timestamp.hpp"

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
constexpr uint32_t GET_PARAMETER_RESPONSE_ID = 0x02035000;
constexpr uint32_t GET_PARAMETER_ID = 0x02035400;
constexpr uint32_t SET_PARAMETER_ID = 0x02035c00;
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

using Clock = std::chrono::steady_clock;

Clock::time_point Deadline(int32_t timeoutMs = CONFIGURATION_READ_TIMEOUT_MS) {
  return Clock::now() + std::chrono::milliseconds{timeoutMs};
}

int32_t ReadAvailable(HAL_CANHandle handle, int32_t apiId,
                      Clock::time_point deadline,
                      HAL_CANReceiveMessage* latest = nullptr);

// SET, GET and GET response IDs use the same parameter index and value width.
enum Parameter : uint32_t {
  IDLE_MODE = 0,
  INVERTED = 1,
  CONTINUOUS_INPUT = 2,
  ABSOLUTE_RANGE_OFFSET = 3,
  NUM_PARAMETERS
};

constexpr uint8_t ParameterSize(Parameter param) {
  return param == INVERTED || param == CONTINUOUS_INPUT ? 1 : 4;
}

struct StatusFrame {
  wpi::util::recursive_mutex readMutex;
  unsigned readDepth = 0;
  int32_t periodMs = -1;  // The initial default is not a re-enable.
  std::optional<int64_t> waitingSince;
  bool discardQueued = false;
  std::array<uint8_t, 8> data{};
  std::optional<int64_t> timestamp;
  uint64_t revision = 0;
};

struct A301Obj {
  std::binary_semaphore configuration{1};
  HAL_CANHandle canHandle = HAL_INVALID_HANDLE;
  int32_t busId;
  int32_t deviceId;
  std::string allocationLocation;
  std::optional<std::array<std::atomic<uint32_t>, NUM_PARAMETERS>>
      simParameters;
  std::atomic<double> throttle{0.0};
  wpi::util::mutex statusMutex;
  std::array<StatusFrame, STATUS_IDS.size()> frames;

  A301Obj() { ResetStatusPeriods(); }

  void ResetStatusPeriods() {
    for (size_t i = 0; i < frames.size(); ++i) {
      SetStatusPeriod(i, DEFAULT_STATUS_PERIODS_MS[i]);
    }
  }

  void SetStatusPeriod(size_t index, int32_t periodMs) {
    std::unique_lock lock{statusMutex};
    auto& frame = frames[index];
    if (frame.periodMs == 0 && periodMs != 0) {
      // A paused simulator can queue multiple packets with the same timestamp
      // as the next delivery. Bound the drain in case it replays indefinitely.
      // Never wait for an in-flight receive or hold statusMutex in a callback.
      frame.discardQueued = HALSIM_IsTimingPaused();
      if (frame.readDepth == 0 && frame.discardQueued) {
        lock.unlock();
        int32_t status = ReadAvailable(canHandle, ApiId(STATUS_IDS[index]),
                                       Deadline(DEFAULT_READ_TIMEOUT_MS));
        lock.lock();
        frame.discardQueued = status != 0;
      }
      frame.waitingSince = wpi::util::Now();
      ++frame.revision;  // Ignore reads already in flight.
    }
    frame.periodMs = periodMs;
  }

  // Reuse the CAN allocation ID, which is never recycled, even on reset.
  HAL_A301Handle Handle() const {
    return createHandle(0, HAL_HandleEnum::A301, 0) | (canHandle & 0xffffff);
  }

  bool BeginConfiguration(Clock::time_point deadline, int32_t* status) {
    // A synchronous callback cannot wait for the transaction that invoked it.
    bool callback = can::IsInMessageCallback();
    if (callback ? configuration.try_acquire()
                 : configuration.try_acquire_until(deadline)) {
      return true;
    }
    *status = callback ? HAL_INCOMPATIBLE_STATE : HAL_CAN_TIMEOUT;
    return false;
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
  if (simulateConfiguration) {
    a301->simParameters.emplace();
  }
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

// Systemcore keeps a single unread frame per bus and full CAN ID. A newer
// reply can replace an unread one. If the slot refills during a read, use
// the latest available sample, even when simulated time is paused and
// timestamps tie. Leave the supplied sample unchanged if nothing newer
// is available. Omit it to discard pending packets.
int32_t ReadAvailable(HAL_CANHandle handle, int32_t apiId,
                      Clock::time_point deadline,
                      HAL_CANReceiveMessage* latest) {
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
HAL_CANReceiveMessage WriteAndReadPacket(
    A301Obj& a301, uint32_t writeId, const HAL_CANMessage& request,
    uint32_t readId, uint8_t responseSize, int32_t* status,
    Clock::time_point deadline, int32_t maxRetries = MAX_READ_RETRIES) {
  bool rtr = (writeId & HAL_CAN_IS_FRAME_REMOTE) != 0;
  for (int32_t retry = 0; retry <= maxRetries; ++retry) {
    auto now = Clock::now();
    if (now >= deadline) {
      *status = HAL_CAN_TIMEOUT;
      return {};
    }
    // Discard queued replies before each attempt. The send timestamp below
    // also filters replies that arrive while CAN is waiting to dispatch.
    auto drainDeadline =
        now + std::chrono::milliseconds{DEFAULT_READ_TIMEOUT_MS};
    *status = ReadAvailable(a301.canHandle, ApiId(readId),
                            std::min(deadline, drainDeadline));
    if (*status != 0) {
      return {};
    }
    // Even an empty read can finish too late to send the request.
    if (Clock::now() >= deadline) {
      *status = HAL_CAN_TIMEOUT;
      return {};
    }

    int64_t sendTime = -1;
    can::WriteCANPacket(a301.canHandle, ApiId(writeId), &request,
                        HAL_CAN_SEND_PERIOD_NO_REPEAT, status, rtr, &sendTime);
    if (sendTime == -1 || *status == HAL_HANDLE_ERROR) {
      return {};
    }
    if (*status != 0) {
      continue;
    }

    // Space retries over the remaining budget. Give an arriving reply the
    // full deadline to drain any newer packets with the same CAN ID.
    now = Clock::now();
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
        if (message.message.dataSize != responseSize) {
          *status = HAL_ERR_CANSessionMux_InvalidBuffer;
          return {};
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

void WriteParameter(A301Obj& a301, Parameter param, uint32_t value,
                    int32_t* status) {
  HAL_CANMessage message{};
  message.dataSize = ParameterSize(param);
  StoreU32LE(message.data, value);
  int32_t apiId = ApiId(SET_PARAMETER_ID + param * API_STRIDE);
  if (!a301.simParameters) {
    HAL_WriteCANPacket(a301.canHandle, apiId, &message, status);
    return;
  }
  // Serialize simulated writes and resets through the local cache update.
  if (!a301.BeginConfiguration(Deadline(), status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] { a301.configuration.release(); }};
  HAL_WriteCANPacket(a301.canHandle, apiId, &message, status);
  if (*status == 0) {
    (*a301.simParameters)[param] = value;
  }
}

uint32_t ReadParameter(A301Obj& a301, Parameter param, int32_t* status) {
  if (a301.simParameters) {
    return (*a301.simParameters)[param];
  }
  auto deadline = Deadline();
  if (!a301.BeginConfiguration(deadline, status)) {
    return 0;
  }
  wpi::util::scope_exit finish{[&] { a301.configuration.release(); }};
  auto response =
      WriteAndReadPacket(a301, GET_PARAMETER_ID + param * API_STRIDE, {},
                         GET_PARAMETER_RESPONSE_ID + param * API_STRIDE,
                         ParameterSize(param), status, deadline);
  auto data = response.message.data;
  return ParameterSize(param) == 1 ? data[0] : LoadU32LE(data);
}

void ResetParameters(HAL_A301Handle handle, uint32_t requestId,
                     uint32_t responseId, uint16_t magic, int32_t* status) {
  auto a301 = GetA301(handle, status);
  auto deadline = Deadline();
  if (!a301 || !a301->BeginConfiguration(deadline, status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] { a301->configuration.release(); }};
  if (a301->simParameters) {
    for (size_t i = 0; i < NUM_PARAMETERS; ++i) {
      if (i != IDLE_MODE || requestId == COMPLETE_FACTORY_RESET_ID) {
        (*a301->simParameters)[i] = 0;
      }
    }
  } else {
    HAL_CANMessage request{};
    request.dataSize = 2;
    request.data[0] = magic & 0xff;
    request.data[1] = magic >> 8;
    // A lost acknowledgement may mean the controller has already reset
    // and changed CAN IDs. Never repeat a reset automatically.
    auto response = WriteAndReadPacket(*a301, requestId, request, responseId, 1,
                                       status, deadline, 0);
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
                          Clock::time_point deadline, int32_t maxRetries) {
  auto response = WriteAndReadPacket(
      a301, GET_STATUS_0_PERIOD_ID + frameIndex * API_STRIDE, {},
      GET_STATUS_0_PERIOD_RESPONSE_ID + frameIndex * API_STRIDE, 4, status,
      deadline, maxRetries);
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
  if (a301.simParameters) {
    std::scoped_lock lock{a301.statusMutex};
    return a301.frames[frameIndex].periodMs;
  }
  auto deadline = Deadline(startup ? INITIAL_PERIOD_TIMEOUT_MS
                                   : CONFIGURATION_READ_TIMEOUT_MS);
  if (!a301.BeginConfiguration(deadline, status)) {
    return 0;
  }
  wpi::util::scope_exit finish{[&] { a301.configuration.release(); }};
  int32_t period = QueryStatusPeriod(a301, frameIndex, status, deadline,
                                     startup ? 0 : MAX_READ_RETRIES);
  if (*status == 0) {
    a301.SetStatusPeriod(frameIndex, period);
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

std::array<uint8_t, 8> ReadPeriodicPacket(A301Obj& a301,
                                          HAL_A301PeriodicFrame frame,
                                          int64_t* timestamp, int32_t* status) {
  auto& cached = a301.frames[frame];
  // Serialize receipt through publication for just this frame. A CAN callback
  // may read recursively, but must never wait for another thread's receive.
  std::unique_lock readLock{cached.readMutex, std::defer_lock};
  if (!can::IsInMessageCallback()) {
    readLock.lock();
  } else if (!readLock.try_lock()) {
    *status = HAL_INCOMPATIBLE_STATE;
    return {};
  }

  std::unique_lock lock{a301.statusMutex};
  if (cached.periodMs != 0) {
    auto revision = cached.revision;
    ++cached.readDepth;
    lock.unlock();
    HAL_CANReceiveMessage message{};
    HAL_ReadCANPacketNew(a301.canHandle, ApiId(STATUS_IDS[frame]), &message,
                         status);
    if (*status == 0 && !ValidStatusPacket(frame, message.message)) {
      *status = HAL_ERR_CANSessionMux_InvalidBuffer;
    }
    lock.lock();
    --cached.readDepth;
    if (*status != 0 && *status != HAL_ERR_CANSessionMux_MessageNotFound) {
      return {};
    }
    // If the re-enable drain was skipped or timed out, equal timestamps are
    // ambiguous until we see an empty queue or a newer packet.
    if (cached.discardQueued && revision == cached.revision &&
        (*status == HAL_ERR_CANSessionMux_MessageNotFound ||
         message.timeStamp > *cached.waitingSince)) {
      cached.discardQueued = false;
    }
    // A nested read or re-enable supersedes this delivery even when
    // timestamps tie with the simulation clock paused.
    auto oldest = cached.waitingSince ? cached.waitingSince : cached.timestamp;
    if (*status == 0 && cached.periodMs != 0 && !cached.discardQueued &&
        revision == cached.revision &&
        (!oldest || message.timeStamp >= *oldest)) {
      std::memcpy(cached.data.data(), message.message.data, cached.data.size());
      cached.timestamp = message.timeStamp;
      ++cached.revision;
      cached.waitingSince.reset();
    }
  }
  if (!cached.timestamp) {
    *status = HAL_ERR_CANSessionMux_MessageNotFound;
    return {};
  }
  int64_t timeoutMs = std::max<int64_t>(
      static_cast<int64_t>(cached.periodMs * 2.1), MINIMUM_PERIODIC_TIMEOUT_MS);
  *timestamp = *cached.timestamp;
  bool expired = *timestamp < wpi::util::Now() - timeoutMs * 1'000'000;
  *status = cached.periodMs == 0 || cached.waitingSince || expired
                ? HAL_CAN_TIMEOUT
                : 0;
  return cached.data;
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
  for (int32_t i = 0; i < static_cast<int32_t>(a301->frames.size()); ++i) {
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
    int32_t readStatus = 0;
    int64_t timestamp;
    ReadPeriodicPacket(*a301, static_cast<HAL_A301PeriodicFrame>(i), &timestamp,
                       &readStatus);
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

  auto deadline = Deadline(DEFAULT_READ_TIMEOUT_MS * (MAX_READ_RETRIES + 1));
  if (!a301->BeginConfiguration(deadline, status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] { a301->configuration.release(); }};
  HAL_CANMessage request{};
  request.dataSize = 8;
  auto response = WriteAndReadPacket(
      *a301, GET_FIRMWARE_VERSION_ID | HAL_CAN_IS_FRAME_REMOTE, request,
      GET_FIRMWARE_VERSION_ID, 8, status, deadline);
  auto data = response.message.data;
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
  WriteParameter(*a301, IDLE_MODE, idleMode, status);
}

HAL_A301IdleMode HAL_GetA301IdleMode(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return HAL_A301_IDLE_MODE_COAST;
  }
  uint32_t mode = ReadParameter(*a301, IDLE_MODE, status);
  if (*status != 0) {
    return HAL_A301_IDLE_MODE_COAST;
  }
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
  WriteParameter(*a301, CONTINUOUS_INPUT, enabled != 0, status);
}

HAL_Bool HAL_GetA301AbsolutePositionContinuousInput(HAL_A301Handle handle,
                                                    int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  return ReadParameter(*a301, CONTINUOUS_INPUT, status) & 1;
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
  WriteParameter(*a301, ABSOLUTE_RANGE_OFFSET,
                 std::bit_cast<uint32_t>(static_cast<float>(offset)), status);
}

double HAL_GetA301AbsoluteEncoderRangeOffset(HAL_A301Handle handle,
                                             int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return 0.0;
  }
  double offset =
      std::bit_cast<float>(ReadParameter(*a301, ABSOLUTE_RANGE_OFFSET, status));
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
  WriteParameter(*a301, INVERTED, inverted != 0, status);
}

HAL_Bool HAL_GetA301Inverted(HAL_A301Handle handle, int32_t* status) {
  auto a301 = GetA301(handle, status);
  if (!a301) {
    return false;
  }
  return ReadParameter(*a301, INVERTED, status) & 1;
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
      frameIndex >= static_cast<int32_t>(a301->frames.size()) || periodMs < 0) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  periodMs = std::min(periodMs, MAX_STATUS_PERIOD_MS);

  // Budget 500 ms per attempt. Unlike GETs, a SET can take over 100 ms
  // to acknowledge on hardware.
  auto deadline =
      Deadline(CONFIGURATION_READ_TIMEOUT_MS * (MAX_READ_RETRIES + 1));
  if (!a301->BeginConfiguration(deadline, status)) {
    return;
  }
  wpi::util::scope_exit finish{[&] { a301->configuration.release(); }};
  if (a301->simParameters) {
    a301->SetStatusPeriod(frameIndex, periodMs);
    return;
  }
  HAL_CANMessage request{};
  request.dataSize = 4;
  StoreU32LE(request.data, periodMs);
  uint32_t responseId =
      SET_STATUS_0_PERIOD_RESPONSE_ID + frameIndex * API_STRIDE;
  auto response = WriteAndReadPacket(
      *a301, SET_STATUS_0_PERIOD_ID + frameIndex * API_STRIDE, request,
      responseId, 5, status, deadline);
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
    auto readbackDeadline = Deadline();
    int32_t actual =
        QueryStatusPeriod(*a301, frameIndex, status, readbackDeadline, 0);
    if (*status != 0) {
      return;
    }
    // A rejection can arrive on the SET ID while GET is in flight. In
    // that case the unchanged period would confirm the old success.
    // Use the rest of the GET timeout for this check.
    *status = ReadAvailable(a301->canHandle, ApiId(responseId),
                            readbackDeadline, &response);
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
  a301->SetStatusPeriod(frameIndex, effective);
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
      frameIndex >= static_cast<int32_t>(a301->frames.size())) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return 0;
  }

  return ReadStatusPeriod(*a301, frameIndex, status);
}

}  // extern "C"
