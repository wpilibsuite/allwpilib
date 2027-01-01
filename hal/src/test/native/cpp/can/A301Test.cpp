// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/A301.h"

#include <algorithm>
#include <array>
#include <barrier>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <limits>
#include <semaphore>
#include <thread>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/hal/CAN.h"
#include "wpi/hal/CANAPITypes.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/handles/HandlesInternal.hpp"
#include "wpi/hal/simulation/CanData.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/hal/simulation/Reset.h"
#include "wpi/hal/simulation/SimDeviceData.h"
#include "wpi/util/scope"
#include "wpi/util/timestamp.hpp"

namespace {

struct SentFrame {
  int32_t busId;
  uint32_t messageId;
  HAL_CANMessage message;
  int32_t periodMs;
};

struct CallbackHandle {
  int32_t handle;
  void (*cancel)(int32_t);

  ~CallbackHandle() { cancel(handle); }
};

CallbackHandle RecordSentFrames(std::vector<SentFrame>& sentFrames) {
  return {HALSIM_RegisterCanSendMessageCallback(
              [](const char*, void* param, int32_t busId, uint32_t messageId,
                 const HAL_CANMessage* message, int32_t periodMs, int32_t*) {
                static_cast<std::vector<SentFrame>*>(param)->push_back(
                    {busId, messageId, *message, periodMs});
              },
              &sentFrames),
          HALSIM_CancelCanSendMessageCallback};
}

// Model a controller that delivers one reply per request, even if simulated
// time has not advanced since its previous reply.
struct PendingReply {
  uint32_t id = 0;
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t request,
             const HAL_CANMessage*, int32_t periodMs, int32_t*) {
            if (periodMs == HAL_CAN_SEND_PERIOD_NO_REPEAT) {
              // Firmware uses RTR. Configuration response IDs are 0x400
              // below their corresponding request IDs.
              *static_cast<uint32_t*>(param) =
                  (request & HAL_CAN_IS_FRAME_REMOTE)
                      ? request & ~HAL_CAN_IS_FRAME_REMOTE
                      : request - 0x400;
            }
          },
          &id),
      HALSIM_CancelCanSendMessageCallback};

  bool Take(uint32_t messageId) {
    if (messageId != id) {
      return false;
    }
    id = 0;
    return true;
  }
};

struct A301Handle {
  HAL_A301Handle handle;

  ~A301Handle() { HAL_FreeA301(handle); }
};

// Select the controller protocol or the local simulated configuration.
auto UseA301CAN(bool useCAN = true) {
  bool enabled = HALSIM_IsSimDeviceEnabled("A301");
  HALSIM_SetSimDeviceEnabled("A301", !useCAN);
  return wpi::util::scope_exit{
      [enabled] { HALSIM_SetSimDeviceEnabled("A301", enabled); }};
}

auto PauseTimingIf(bool pause) {
  bool shouldPause = pause && !HALSIM_IsTimingPaused();
  if (shouldPause) {
    HALSIM_PauseTiming();
  }
  return wpi::util::scope_exit{[shouldPause] {
    if (shouldPause) {
      HALSIM_ResumeTiming();
    }
  }};
}

void StoreU32LE(uint8_t* data, uint32_t value) {
  data[0] = value;
  data[1] = value >> 8;
  data[2] = value >> 16;
  data[3] = value >> 24;
}

void StoreFloatLE(uint8_t* data, float value) {
  StoreU32LE(data, std::bit_cast<uint32_t>(value));
}

float LoadFloatLE(const uint8_t* data) {
  uint32_t value = data[0] | (static_cast<uint32_t>(data[1]) << 8) |
                   (static_cast<uint32_t>(data[2]) << 16) |
                   (static_cast<uint32_t>(data[3]) << 24);
  return std::bit_cast<float>(value);
}

TEST_CASE("A301 initialization handles control frame errors", "[hal][a301]") {
  HAL_Initialize();
  struct SendData {
    int failedStops = 0;
    int32_t startStatus = 0;
    int starts = 0;
  } data;
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
             int32_t periodMs, int32_t* status) {
            auto& data = *static_cast<SendData*>(param);
            if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING &&
                data.failedStops > 0) {
              --data.failedStops;
              *status = HAL_CAN_BUFFER_OVERRUN;
            } else if (periodMs > 0) {
              ++data.starts;
              *status = data.startStatus;
            }
          },
          &data),
      HALSIM_CancelCanSendMessageCallback};

  int32_t status = 0;
  data.failedStops = 2;
  CHECK(HAL_InitializeA301(0, 5, "A301Test", &status) == HAL_INVALID_HANDLE);
  CHECK(status == HAL_CAN_BUFFER_OVERRUN);
  CHECK(data.starts == 0);

  // Keep the handle and the original diagnostic when scheduling fails.
  for (int32_t failure :
       {HAL_ERR_CANSessionMux_NotInitialized, HAL_INCOMPATIBLE_STATE}) {
    data.startStatus = failure;
    A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
    REQUIRE(motor.handle != HAL_INVALID_HANDLE);
    CHECK(status == failure);
  }
  CHECK(data.starts == 2);

  // A transient stop error is retried.
  data.startStatus = 0;
  data.failedStops = 1;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  REQUIRE(motor.handle != HAL_INVALID_HANDLE);
  CHECK(data.starts == 3);

  data.startStatus = HAL_WARN_CANSessionMux_TxQueueFull;
  A301Handle queued{HAL_InitializeA301(0, 6, "A301Test", &status)};
  CHECK(status == HAL_WARN_CANSessionMux_TxQueueFull);
  CHECK(queued.handle != HAL_INVALID_HANDLE);
}

TEST_CASE("A301 rejects invalid floats before changing control modes",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 3, "A301Test", &status)};
  REQUIRE(status == 0);
  std::vector<SentFrame> frames;
  auto callback = RecordSentFrames(frames);
  for (double value :
       {std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(), -1e100, 1e100}) {
    CAPTURE(value);
    HAL_SetA301Setpoint(motor.handle, value, HAL_A301_CONTROL_TYPE_VELOCITY,
                        0.0, &status);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
    HAL_SetA301Setpoint(motor.handle, 0.25,
                        HAL_A301_CONTROL_TYPE_ABSOLUTE_POSITION, value,
                        &status);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
    HAL_SetA301RelativeEncoderPosition(motor.handle, value, &status);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
    HAL_SetA301AbsoluteEncoderPosition(motor.handle, value, &status);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  }
  HAL_SetA301Setpoint(motor.handle, 0.25,
                      HAL_A301_CONTROL_TYPE_RELATIVE_POSITION, 1e-55, &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  CHECK(frames.empty());
  HAL_SetA301Setpoint(motor.handle, 0.25, HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0,
                      &status);
  CHECK(status == 0);
  REQUIRE(frames.size() == 1);
  CHECK(frames[0].periodMs == 20);
}

TEST_CASE("A301 setpoint frames", "[hal][a301]") {
  HAL_Initialize();
  std::vector<SentFrame> sentFrames;
  struct SendData {
    std::vector<SentFrame>* sentFrames;
    bool rejectStop = false;
  } sendData{&sentFrames};
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t busId, uint32_t messageId,
             const HAL_CANMessage* message, int32_t periodMs, int32_t* status) {
            auto data = static_cast<SendData*>(param);
            data->sentFrames->push_back({busId, messageId, *message, periodMs});
            if (data->rejectStop &&
                periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
              *status = HAL_CAN_BUFFER_OVERRUN;
            }
          },
          &sendData),
      HALSIM_CancelCanSendMessageCallback};

  int32_t status = 0;
  A301Handle a301{HAL_InitializeA301(0, 3, "A301Test", &status)};
  REQUIRE(status == 0);
  REQUIRE(a301.handle != HAL_INVALID_HANDLE);
  sentFrames.clear();

  HAL_SetA301Setpoint(a301.handle, 0.25, HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0,
                      &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 1);
  CHECK(sentFrames[0].busId == 0);
  CHECK(sentFrames[0].messageId == (0x02030080u | 3));
  CHECK(sentFrames[0].periodMs == 20);
  CHECK(sentFrames[0].message.dataSize == 8);
  CHECK(LoadFloatLE(sentFrames[0].message.data) == 0.25f);
  CHECK(LoadFloatLE(sentFrames[0].message.data + 4) == 0.0f);

  sentFrames.clear();
  HAL_SetA301Setpoint(a301.handle, 125.0, HAL_A301_CONTROL_TYPE_VELOCITY, 0.0,
                      &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 2);
  CHECK(sentFrames[0].messageId == (0x02030080u | 3));
  CHECK(sentFrames[0].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);
  CHECK(sentFrames[1].messageId == (0x02030000u | 3));
  CHECK(sentFrames[1].periodMs == 20);
  CHECK(LoadFloatLE(sentFrames[1].message.data) == 125.0f);

  sendData.rejectStop = true;
  sentFrames.clear();
  HAL_SetA301Setpoint(a301.handle, 0.25,
                      HAL_A301_CONTROL_TYPE_ABSOLUTE_POSITION, 0.0, &status);
  CHECK(status == HAL_CAN_BUFFER_OVERRUN);
  REQUIRE(sentFrames.size() == 1);
  CHECK(sentFrames[0].messageId == (0x02030000u | 3));
  CHECK(sentFrames[0].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);

  // A rejected switch leaves the original control timer in place.
  sendData.rejectStop = false;
  sentFrames.clear();
  HAL_SetA301Setpoint(a301.handle, 0.0, HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0,
                      &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 2);
  CHECK(sentFrames[0].messageId == (0x02030000u | 3));
  CHECK(sentFrames[0].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);
  CHECK(sentFrames[1].messageId == (0x02030080u | 3));
  CHECK(sentFrames[1].periodMs == 20);
  CHECK(LoadFloatLE(sentFrames[1].message.data) == 0.0f);

  sentFrames.clear();
  HAL_SetA301Setpoint(a301.handle, 0.25,
                      HAL_A301_CONTROL_TYPE_ABSOLUTE_POSITION, 0.0, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 2);
  CHECK(sentFrames[0].messageId == (0x02030080u | 3));
  CHECK(sentFrames[0].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);
  CHECK(sentFrames[1].messageId == (0x02030200u | 3));
  CHECK(sentFrames[1].periodMs == 20);

  sentFrames.clear();
  HAL_SetA301Inverted(a301.handle, true, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 1);
  CHECK(sentFrames[0].messageId == (0x02035c40u | 3));
  CHECK(sentFrames[0].periodMs == 0);
  CHECK(sentFrames[0].message.dataSize == 1);
  CHECK(sentFrames[0].message.data[0] == 1);

  // The controller applies inversion to the output.
  sentFrames.clear();
  HAL_SetA301Setpoint(a301.handle, 6.0, HAL_A301_CONTROL_TYPE_VOLTAGE, 0.0,
                      &status);
  REQUIRE(status == 0);
  REQUIRE_FALSE(sentFrames.empty());
  CHECK(sentFrames.back().messageId == (0x02030080u | 3));
  CHECK(LoadFloatLE(sentFrames.back().message.data) == 0.5f);

  sentFrames.clear();
  HAL_SetA301Setpoint(a301.handle, 3.0, HAL_A301_CONTROL_TYPE_RELATIVE_POSITION,
                      0.0, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 2);
  CHECK(sentFrames.back().messageId == (0x02030100u | 3));
  CHECK(LoadFloatLE(sentFrames.back().message.data) == 3.0f);

  sentFrames.clear();
  HAL_SetA301Setpoint(a301.handle, 0.25,
                      HAL_A301_CONTROL_TYPE_ABSOLUTE_POSITION, 0.0, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 2);
  CHECK(sentFrames.back().messageId == (0x02030200u | 3));
  CHECK(LoadFloatLE(sentFrames.back().message.data) == 0.25f);

  sentFrames.clear();
  HAL_SetA301RelativeEncoderPosition(a301.handle, 3.0, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 1);
  CHECK(sentFrames[0].messageId == (0x02032800u | 3));
  CHECK(LoadFloatLE(sentFrames[0].message.data) == 3.0f);

  sentFrames.clear();
  HAL_SetA301AbsoluteEncoderPosition(a301.handle, 0.25, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 1);
  CHECK(sentFrames[0].messageId == (0x02032840u | 3));
  CHECK(LoadFloatLE(sentFrames[0].message.data) == 0.25f);
}

TEST_CASE("A301 throttle follows the last scheduled command across threads",
          "[hal][a301]") {
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  float scheduled = 0;
  CallbackHandle callback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t,
             const HAL_CANMessage* message, int32_t period, int32_t*) {
            if (period > 0) {
              *static_cast<float*>(param) = LoadFloatLE(message->data);
            }
          },
          &scheduled),
      HALSIM_CancelCanSendMessageCallback};
  std::array<int32_t, 2> results{};
  int mismatches = 0;
  std::barrier sync{
      2, [&]() noexcept {
        if (results[0] || results[1] ||
            HAL_GetA301Throttle(motor.handle, &status) != scheduled ||
            status != 0) {
          ++mismatches;
        }
      }};
  auto write = [&](int index, double throttle) {
    for (int i = 0; i < 1000; ++i) {
      HAL_SetA301Setpoint(motor.handle, throttle,
                          HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0,
                          &results[index]);
      sync.arrive_and_wait();
    }
  };
  std::thread writer{write, 0, 0.25};
  write(1, 0.75);
  writer.join();
  CHECK(mismatches == 0);
}

TEST_CASE("A301 finishes closing after the last send callback", "[hal][a301]") {
  HAL_Initialize();
  enum class Trigger { FREE, RESET, STARTUP };
  auto trigger = GENERATE(Trigger::FREE, Trigger::RESET, Trigger::STARTUP);
  CAPTURE(trigger);
  int32_t status = 0;
  A301Handle motor{HAL_INVALID_HANDLE};
  if (trigger != Trigger::STARTUP) {
    motor.handle = HAL_InitializeA301(0, 5, "A301Test", &status);
    REQUIRE(status == 0);
  }

  struct State {
    Trigger trigger;
    HAL_A301Handle handle;
    bool closed = false;
    int32_t lookupStatus = 0;
    int32_t reopenStatus = 0;
  } state{trigger, motor.handle};
  CallbackHandle closeCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
             int32_t periodMs, int32_t*) {
            auto& state = *static_cast<State*>(param);
            if (state.closed || periodMs <= 0) {
              return;
            }
            state.closed = true;
            if (state.trigger == Trigger::RESET ||
                state.trigger == Trigger::STARTUP) {
              wpi::hal::HandleBase::ResetGlobalHandles();
            } else {
              HAL_FreeA301(state.handle);
            }
            // The old handle is invalid but the bus/device pair is reserved.
            HAL_GetA301DeviceId(state.handle, &state.lookupStatus);
            A301Handle early{
                HAL_InitializeA301(0, 5, "A301Test", &state.reopenStatus)};
            HAL_GetLastError(&state.reopenStatus);
          },
          &state),
      HALSIM_CancelCanSendMessageCallback};

  // A scheduler registered after the close callback still sees the send.
  std::vector<SentFrame> frames;
  auto scheduler = RecordSentFrames(frames);
  if (trigger == Trigger::STARTUP) {
    motor.handle = HAL_InitializeA301(0, 5, "A301Test", &status);
    CHECK(motor.handle == HAL_INVALID_HANDLE);
  } else {
    HAL_SetA301Setpoint(motor.handle, 125.0, HAL_A301_CONTROL_TYPE_VELOCITY,
                        0.0, &status);
  }
  REQUIRE(state.closed);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(state.lookupStatus == HAL_HANDLE_ERROR);
  CHECK(state.reopenStatus == HAL_RESOURCE_IS_ALLOCATED);
  uint32_t id = (trigger == Trigger::STARTUP ? 0x02030080u : 0x02030000u) | 5;
  REQUIRE(std::any_of(frames.begin(), frames.end(), [id](const auto& f) {
    return f.messageId == id && f.periodMs > 0;
  }));
  auto last = std::find_if(frames.rbegin(), frames.rend(),
                           [id](const auto& f) { return f.messageId == id; });
  REQUIRE(last != frames.rend());
  CHECK(last->periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);
  A301Handle replacement{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(replacement.handle != HAL_INVALID_HANDLE);
}

TEST_CASE("A301 rejects short status frames without losing the valid sample",
          "[hal][a301]") {
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  uint8_t size = 8;
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto size = *static_cast<uint8_t*>(param);
            if (id == (0x0203b880u | 5) && size) {
              message->timeStamp = wpi::util::Now();
              message->message.dataSize = size;
              StoreFloatLE(message->message.data, size == 8 ? 80.f : 40.f);
            }
          },
          &size),
      HALSIM_CancelCanReceiveMessageCallback,
  };
  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  REQUIRE(status == 0);
  size = 4;
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  size = 0;
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  REQUIRE(status == 0);
  CHECK(frame.encoderVelocity == 80.0);
}

TEST_CASE("A301 concurrent status reads cache the last delivery",
          "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Controller {
    int delivery = 0;
    bool tied;
  } controller{0, GENERATE(false, true)};
  CAPTURE(controller.tied);
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& c = *static_cast<Controller*>(param);
            if (id != 0x0203b885 || c.delivery == 2) {
              return;
            }
            bool first = ++c.delivery == 1;
            message->timeStamp = wpi::util::Now() - (first && !c.tied ? 1 : 0);
            message->message.dataSize = 8;
            StoreFloatLE(message->message.data, first ? 40.f : 125.f);
          },
          &controller),
      HALSIM_CancelCanReceiveMessageCallback};

  constexpr int iterations = 1000;
  std::array<int32_t, 2> results{};
  std::barrier sync{3};
  auto read = [&](int index) {
    for (int i = 0; i < iterations; ++i) {
      HAL_A301PeriodicStatus2 frame{};
      sync.arrive_and_wait();
      HAL_GetA301PeriodicStatus2(motor.handle, &frame, &results[index]);
      sync.arrive_and_wait();
    }
  };
  std::thread first{read, 0};
  std::thread second{read, 1};
  int mismatches = 0;
  for (int i = 0; i < iterations; ++i) {
    controller.delivery = 0;
    HALSIM_StepTiming(2);
    sync.arrive_and_wait();
    sync.arrive_and_wait();
    // Inspect the cache after both reads, without delivering a third packet.
    HAL_A301PeriodicStatus2 frame{};
    HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
    if (results[0] || results[1] || status || controller.delivery != 2 ||
        frame.encoderVelocity != 125.0 || frame.timestamp != wpi::util::Now()) {
      ++mismatches;
    }
  }
  first.join();
  second.join();
  CHECK(mismatches == 0);
}

TEST_CASE("A301 nested status reads keep the newer delivery", "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Controller {
    HAL_A301Handle handle;
    int delivery = 0;
    HAL_A301PeriodicStatus2 nested{};
    int32_t nestedStatus = 0;
  } controller{motor.handle};
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& c = *static_cast<Controller*>(param);
            if (id != 0x0203b885 || c.delivery == 2) {
              return;
            }
            bool first = ++c.delivery == 1;
            message->timeStamp = wpi::util::Now();
            message->message.dataSize = 8;
            StoreFloatLE(message->message.data, first ? 40.f : 125.f);
            if (first) {
              HAL_GetA301PeriodicStatus2(c.handle, &c.nested, &c.nestedStatus);
            }
          },
          &controller),
      HALSIM_CancelCanReceiveMessageCallback};

  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(controller.nestedStatus == 0);
  CHECK(controller.nested.encoderVelocity == 125.0);
  CHECK(status == 0);
  CHECK(frame.encoderVelocity == 125.0);
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == 0);
  CHECK(frame.encoderVelocity == 125.0);
}

TEST_CASE("A301 busy status reads allow other frames and period changes",
          "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Controller {
    HAL_A301Handle handle;
    std::binary_semaphore reading{0};
    std::binary_semaphore resume{0};
    bool resumed = false;
    int32_t nestedStatus = 0;
  } controller{motor.handle};
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& c = *static_cast<Controller*>(param);
            message->timeStamp = wpi::util::Now();
            message->message.dataSize = 8;
            if (id == 0x0203b885 && !c.resumed) {
              c.reading.release();
              c.resumed = c.resume.try_acquire_for(std::chrono::seconds{2});
            } else if (id == 0x0203b8c5) {
              HAL_A301PeriodicStatus2 nested{};
              HAL_GetA301PeriodicStatus2(c.handle, &nested, &c.nestedStatus);
            }
          },
          &controller),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t readStatus = 0;
  {
    std::thread reader{[&] {
      HAL_A301PeriodicStatus2 frame{};
      HAL_GetA301PeriodicStatus2(motor.handle, &frame, &readStatus);
    }};
    wpi::util::scope_exit finish{[&] {
      controller.resume.release();
      reader.join();
    }};
    REQUIRE(controller.reading.try_acquire_for(std::chrono::seconds{2}));
    HAL_A301PeriodicStatus3 frame{};
    HAL_GetA301PeriodicStatus3(motor.handle, &frame, &status);
    CHECK(status == 0);
    CHECK(controller.nestedStatus == HAL_INCOMPATIBLE_STATE);
    // The packet already in flight cannot satisfy the re-enabled frame.
    HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 0, &status);
    CHECK(status == 0);
    HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 20, &status);
    CHECK(status == 0);
  }
  REQUIRE(controller.resumed);
  CHECK(readStatus == HAL_ERR_CANSessionMux_MessageNotFound);

  // A second queued packet shares the re-enable timestamp. Only a newer
  // packet can establish freshness without an intervening empty read.
  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == HAL_ERR_CANSessionMux_MessageNotFound);
  HALSIM_StepTiming(1);
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == 0);
  CHECK(frame.timestamp == wpi::util::Now());
}

TEST_CASE("A301 connection follows fresh enabled status frames",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Controller {
    PendingReply pending;
    uint32_t nextId = 0;
    uint8_t size = 8;
    uint32_t period = 0;
    int64_t age = 0;
  } controller;
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& c = *static_cast<Controller*>(param);
            if (id == c.nextId) {
              c.nextId = 0;
              message->timeStamp = wpi::util::Now() - c.age;
              message->message.dataSize = c.size;
            } else if ((id & ~0xffu) == 0x02034800 && c.pending.Take(id)) {
              message->timeStamp = wpi::util::Now();
              message->message.dataSize = 5;
              StoreU32LE(message->message.data + 1, c.period);
            } else if (id == 0x020340c5 && c.pending.Take(id)) {
              message->timeStamp = wpi::util::Now();
              message->message.dataSize = 4;
              StoreU32LE(message->message.data, c.period);
            }
          },
          &controller),
      HALSIM_CancelCanReceiveMessageCallback};
  std::vector<SentFrame> sent;
  auto record = RecordSentFrames(sent);
  CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
  CHECK(status == 0);
  controller.size = 4;
  controller.nextId = 0x0203b805;
  CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
  CHECK(status == 0);

  controller.size = 8;
  for (uint32_t id : {0x0203b805u, 0x0203b845u, 0x0203b885u, 0x0203b8c5u}) {
    CAPTURE(id);
    controller.nextId = id;
    REQUIRE(HAL_IsA301Connected(motor.handle, &status));
    REQUIRE(status == 0);
    CHECK(controller.nextId == 0);
    HALSIM_StepTiming(500'000'000);
    CHECK(HAL_IsA301Connected(motor.handle, &status));
    HALSIM_StepTiming(1);
    CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
    CHECK(status == 0);
  }
  CHECK(sent.empty());

  // Disabling a frame immediately excludes its still-fresh cached sample.
  controller.nextId = 0x0203b8c5;
  REQUIRE(HAL_IsA301Connected(motor.handle, &status));
  HAL_A301PeriodicStatus3 frame{};
  HAL_GetA301PeriodicStatus3(motor.handle, &frame, &status);
  CHECK(status == 0);
  CHECK(frame.timestamp == wpi::util::Now());

  // Leave a second packet unread. With time paused it will have the same
  // timestamp as a packet sent immediately after re-enabling Status 3.
  controller.nextId = 0x0203b8c5;
  for (auto id : {HAL_A301_STATUS_3, HAL_A301_STATUS_2, HAL_A301_STATUS_1,
                  HAL_A301_STATUS_0}) {
    HAL_SetA301StatusFramePeriod(motor.handle, id, 0, &status);
    REQUIRE(status == 0);
    CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
    CHECK(status == 0);
  }
  HAL_GetA301PeriodicStatus3(motor.handle, &frame, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(frame.timestamp == wpi::util::Now());

  auto stoppedAt = frame.timestamp;
  controller.period = 20;
  SECTION("re-enabled by a write") {
    HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_3, 20, &status);
    REQUIRE(status == 0);
  }
  SECTION("re-enabled by a readback") {
    HALSIM_StepTiming(2);
    controller.age = 2;
    REQUIRE(HAL_GetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_3,
                                         &status) == 20);
    REQUIRE(status == 0);
  }
  CHECK(controller.nextId == 0);
  CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
  HAL_GetA301PeriodicStatus3(motor.handle, &frame, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(frame.timestamp == stoppedAt);

  // A late delivery can be newer than the cache but predate re-enable.
  controller.nextId = 0x0203b8c5;
  controller.age = 1;
  CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
  HAL_GetA301PeriodicStatus3(motor.handle, &frame, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(frame.timestamp == stoppedAt);
  controller.age = 0;
  controller.size = 4;
  controller.nextId = 0x0203b8c5;
  HAL_GetA301PeriodicStatus3(motor.handle, &frame, &status);
  CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
  // A new delivery can have the same payload and timestamp with time paused.
  controller.size = 8;
  controller.nextId = 0x0203b8c5;
  CHECK(HAL_IsA301Connected(motor.handle, &status));
  HAL_GetA301PeriodicStatus3(motor.handle, &frame, &status);
  CHECK(status == 0);
  CHECK(frame.timestamp == wpi::util::Now());
  CHECK_FALSE(HAL_IsA301Connected(HAL_INVALID_HANDLE, &status));
  CHECK(status == HAL_HANDLE_ERROR);
}

TEST_CASE("A301 drains queued status packets on re-enable with time paused",
          "[hal][a301]") {
  HAL_Initialize();
  bool useCAN = GENERATE(false, true);
  CAPTURE(useCAN);
  auto can = UseA301CAN(useCAN);
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Controller {
    PendingReply pending;
    uint32_t period = 0;
    int queued = 2;
    bool slow = false;
  } controller;
  controller.slow = GENERATE(false, true);
  CAPTURE(controller.slow);
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& c = *static_cast<Controller*>(param);
            message->timeStamp = wpi::util::Now();
            if (id == 0x0203b885 && c.queued > 0) {
              if (c.slow && c.queued == 2) {
                // Leave the second packet queued past the 20 ms drain limit.
                std::this_thread::sleep_for(std::chrono::milliseconds{30});
              }
              --c.queued;
              message->message.dataSize = 8;
              StoreFloatLE(message->message.data, 125.0f);
            } else if (id == 0x02034885 && c.pending.Take(id)) {
              message->message.dataSize = 5;
              StoreU32LE(message->message.data + 1, c.period);
            }
          },
          &controller),
      HALSIM_CancelCanReceiveMessageCallback};

  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 0, &status);
  REQUIRE(status == 0);
  controller.period = 20;
  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 20, &status);
  REQUIRE(status == 0);
  CHECK(controller.queued == (controller.slow ? 1 : 0));
  CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));
  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == HAL_ERR_CANSessionMux_MessageNotFound);

  // The next delivery is fresh even with the same payload and timestamp.
  controller.queued = 1;
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == 0);
  CHECK(frame.encoderVelocity == 125.0);
  CHECK(frame.timestamp == wpi::util::Now());
  CHECK(HAL_IsA301Connected(motor.handle, &status));
}

TEST_CASE("A301 periodic status decoding", "[hal][a301]") {
  HAL_Initialize();
  std::array<uint8_t, 8> status0{};
  int16_t appliedOutput = 16222;
  status0[0] = appliedOutput;
  status0[1] = appliedOutput >> 8;
  uint16_t voltage = 1638;
  uint16_t current = 273;
  status0[2] = voltage;
  status0[3] = (voltage >> 8) | ((current & 0x0f) << 4);
  status0[4] = current >> 4;
  status0[5] = 42;
  status0[6] = 1 | (HAL_A301_GEARBOX_RPM_500 << 1);

  std::array<uint8_t, 8> status1{0x81, 0xc1, 0x81, 0x42,
                                 0x41, 0x42, 0xf5, 0x00};
  std::array<uint8_t, 8> status2{};
  StoreFloatLE(status2.data(), 123.5f);
  StoreFloatLE(status2.data() + 4, 4.25f);
  std::array<uint8_t, 8> status3{};
  StoreFloatLE(status3.data() + 4, -0.25f);

  struct ReceiveData {
    std::array<uint8_t, 8>* status0;
    std::array<uint8_t, 8>* status1;
    std::array<uint8_t, 8>* status2;
    std::array<uint8_t, 8>* status3;
  } receiveData{&status0, &status1, &status2, &status3};

  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t messageId,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto data = static_cast<ReceiveData*>(param);
            std::array<uint8_t, 8>* source = nullptr;
            switch (messageId & ~0x3fu) {
              case 0x0203b800:
                source = data->status0;
                break;
              case 0x0203b840:
                source = data->status1;
                break;
              case 0x0203b880:
                source = data->status2;
                break;
              case 0x0203b8c0:
                source = data->status3;
                break;
              default:
                return;
            }
            if (!source) {
              return;
            }
            message->timeStamp = wpi::util::Now();
            message->message.dataSize = source->size();
            std::memcpy(message->message.data, source->data(), source->size());
            *status = 0;
          },
          &receiveData),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t status = 0;
  A301Handle a301{HAL_InitializeA301(0, 4, "A301Test", &status)};
  REQUIRE(status == 0);

  HAL_SetA301Inverted(a301.handle, true, &status);
  REQUIRE(status == 0);
  HAL_A301PeriodicStatus0 frame0{};
  HAL_GetA301PeriodicStatus0(a301.handle, &frame0, &status);
  REQUIRE(status == 0);
  CHECK(frame0.appliedOutput == Catch::Approx(0.5).margin(0.001));
  CHECK(frame0.voltage == Catch::Approx(12.0).margin(0.01));
  CHECK(frame0.current == Catch::Approx(10.0).margin(0.02));
  CHECK(frame0.motorTemperature == 42);
  CHECK(frame0.primaryHeartbeatLock);
  CHECK(frame0.gearboxRPM == HAL_A301_GEARBOX_RPM_500);

  HAL_A301PeriodicStatus1 frame1{};
  HAL_GetA301PeriodicStatus1(a301.handle, &frame1, &status);
  REQUIRE(status == 0);
  CHECK(frame1.otherFault);
  CHECK(frame1.firmwareFault);
  CHECK(frame1.motorStartupFault);
  CHECK(frame1.overvoltageWarning);
  CHECK(frame1.motorLoopSpeedWarning);
  CHECK(frame1.brownoutWarning);
  CHECK(frame1.otherWarning);
  CHECK(frame1.motorTypeStickyFault);
  CHECK(frame1.overvoltageStickyWarning);
  CHECK(frame1.overcurrentStickyWarning);
  CHECK(frame1.hasResetStickyWarning);
  CHECK(frame1.isFollower);
  CHECK(frame1.configGeneration == 10);

  HAL_A301PeriodicStatus2 frame2{};
  HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
  REQUIRE(status == 0);
  CHECK(frame2.encoderVelocity == 123.5);
  CHECK(frame2.relativeEncoderPosition == 4.25);

  HAL_A301PeriodicStatus3 frame3{};
  HAL_GetA301PeriodicStatus3(a301.handle, &frame3, &status);
  REQUIRE(status == 0);
  CHECK(frame3.absoluteEncoderPosition == -0.25);

  // An invalid field invalidates the entire frame. Keep the last good
  // sample and timestamp for a subsequent read with no new data.
  for (float invalid : {std::numeric_limits<float>::quiet_NaN(),
                        std::numeric_limits<float>::infinity(),
                        -std::numeric_limits<float>::infinity()}) {
    for (int offset : {0, 4}) {
      auto bad = status2;
      StoreFloatLE(bad.data() + offset, invalid);
      receiveData.status2 = &bad;
      HAL_A301PeriodicStatus2 sample{};
      HAL_GetA301PeriodicStatus2(a301.handle, &sample, &status);
      CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
      receiveData.status2 = nullptr;
      HAL_GetA301PeriodicStatus2(a301.handle, &sample, &status);
      REQUIRE(status == 0);
      CHECK(sample.timestamp == frame2.timestamp);
      CHECK(sample.encoderVelocity == frame2.encoderVelocity);
      CHECK(sample.relativeEncoderPosition == frame2.relativeEncoderPosition);
    }
    StoreFloatLE(status3.data() + 4, invalid);
    HAL_A301PeriodicStatus3 sample{};
    HAL_GetA301PeriodicStatus3(a301.handle, &sample, &status);
    CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  }

  // A second read without a new frame returns this controller's cached sample.
  receiveData.status3 = nullptr;
  HAL_A301PeriodicStatus3 cached{};
  HAL_GetA301PeriodicStatus3(a301.handle, &cached, &status);
  REQUIRE(status == 0);
  CHECK(cached.timestamp == frame3.timestamp);
  CHECK(cached.absoluteEncoderPosition == frame3.absoluteEncoderPosition);

  // Reserved status 3 bits are not an encoder measurement.
  receiveData.status3 = &status3;
  StoreFloatLE(status3.data(), std::numeric_limits<float>::quiet_NaN());
  StoreFloatLE(status3.data() + 4, 0.375f);
  HAL_GetA301PeriodicStatus3(a301.handle, &cached, &status);
  REQUIRE(status == 0);
  CHECK(cached.absoluteEncoderPosition == 0.375);
}

TEST_CASE("A301 configuration request and response frames", "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  bool pauseTiming = GENERATE(false, true);
  CAPTURE(pauseTiming);
  auto timing = PauseTimingIf(pauseTiming);

  std::vector<SentFrame> sentFrames;
  struct Response {
    PendingReply pending;
    int oldFirmwareReplies = 0;
    bool oldInvertedReply = false;
    uint32_t idleMode = HAL_A301_IDLE_MODE_BRAKE;
    uint8_t inverted = 0xfe;
    float offset = 0.125f;
  } response;
  auto sendCallback = RecordSentFrames(sentFrames);
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t messageId,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& response = *static_cast<Response*>(param);
            if (messageId == (0x02033800u | 5) && response.oldFirmwareReplies) {
              --response.oldFirmwareReplies;
            } else if (messageId == (0x02035040u | 5) &&
                       response.oldInvertedReply) {
              // Deliver the malformed old frame once before the valid reply.
              response.oldInvertedReply = false;
              message->timeStamp = wpi::util::Now();
              message->message.dataSize = 2;
              return;
            } else if (!response.pending.Take(messageId)) {
              return;
            }
            std::array<uint8_t, 8> data{};
            uint8_t dataSize = 0;
            switch (messageId & ~0x3fu) {
              case 0x02033800:
                data = {27, 1, 0x12, 0x34, 11, 2, 0, 0};
                dataSize = 8;
                break;
              case 0x02035000:
                StoreU32LE(data.data(), response.idleMode);
                dataSize = 4;
                break;
              case 0x02035040:
                data[0] = response.inverted;
                dataSize = 1;
                break;
              case 0x02035080:
                data[0] = 1;
                dataSize = 1;
                break;
              case 0x020350c0:
                StoreFloatLE(data.data(), response.offset);
                dataSize = 4;
                break;
              default:
                return;
            }
            message->timeStamp = wpi::util::Now();
            message->message.dataSize = dataSize;
            std::memcpy(message->message.data, data.data(), dataSize);
            *status = 0;
          },
          &response),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t status = 0;
  A301Handle a301{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  sentFrames.clear();

  // Both queued replies and the fresh one are identical with time paused.
  response.oldFirmwareReplies = 2;
  HAL_A301FirmwareVersion version{};
  HAL_GetA301FirmwareVersion(a301.handle, &version, &status);
  REQUIRE(status == 0);
  CHECK(response.oldFirmwareReplies == 0);
  CHECK(response.pending.id == 0);
  CHECK(version.major == 27);
  CHECK(version.minor == 1);
  CHECK(version.patch == 0x1234);
  CHECK(version.prerelease == 11);
  CHECK(version.hardwareRevision == 2);
  CHECK(version.raw == 0x1b011234);
  REQUIRE(sentFrames.size() == 1);
  CHECK(sentFrames[0].messageId ==
        ((0x02033800u | 5) | HAL_CAN_IS_FRAME_REMOTE));
  CHECK(sentFrames[0].message.dataSize == 8);

  sentFrames.clear();
  HAL_SetA301IdleMode(a301.handle, HAL_A301_IDLE_MODE_BRAKE, &status);
  REQUIRE(status == 0);
  HAL_SetA301Inverted(a301.handle, true, &status);
  REQUIRE(status == 0);
  HAL_SetA301AbsolutePositionContinuousInput(a301.handle, true, &status);
  REQUIRE(status == 0);
  HAL_SetA301AbsoluteEncoderRangeOffset(a301.handle, 0.25, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 4);
  CHECK(sentFrames[0].messageId == (0x02035c00u | 5));
  CHECK(sentFrames[0].message.dataSize == 4);
  CHECK(sentFrames[0].message.data[0] == 1);
  CHECK(sentFrames[0].message.data[1] == 0);
  CHECK(sentFrames[0].message.data[2] == 0);
  CHECK(sentFrames[0].message.data[3] == 0);
  CHECK(sentFrames[1].messageId == (0x02035c40u | 5));
  CHECK(sentFrames[1].message.dataSize == 1);
  CHECK(sentFrames[1].message.data[0] == 1);
  CHECK(sentFrames[2].messageId == (0x02035c80u | 5));
  CHECK(sentFrames[2].message.dataSize == 1);
  CHECK(sentFrames[2].message.data[0] == 1);
  CHECK(sentFrames[3].messageId == (0x02035cc0u | 5));
  CHECK(sentFrames[3].message.dataSize == 4);
  CHECK(LoadFloatLE(sentFrames[3].message.data) == 0.25f);

  sentFrames.clear();
  CHECK(HAL_GetA301IdleMode(a301.handle, &status) == HAL_A301_IDLE_MODE_BRAKE);
  REQUIRE(status == 0);
  // Read the controller's setting even when it differs from the last write.
  response.oldInvertedReply = true;
  CHECK_FALSE(HAL_GetA301Inverted(a301.handle, &status));
  CHECK_FALSE(response.oldInvertedReply);
  REQUIRE(status == 0);
  response.inverted = 0xff;
  CHECK(HAL_GetA301Inverted(a301.handle, &status));
  REQUIRE(status == 0);
  CHECK(HAL_GetA301AbsolutePositionContinuousInput(a301.handle, &status));
  REQUIRE(status == 0);
  CHECK(HAL_GetA301AbsoluteEncoderRangeOffset(a301.handle, &status) == 0.125);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 5);
  CHECK(sentFrames[0].messageId == (0x02035400u | 5));
  CHECK(sentFrames[1].messageId == (0x02035440u | 5));
  CHECK(sentFrames[2].messageId == (0x02035440u | 5));
  CHECK(sentFrames[3].messageId == (0x02035480u | 5));
  CHECK(sentFrames[4].messageId == (0x020354c0u | 5));
  for (auto& frame : sentFrames) {
    CHECK(frame.message.dataSize == 0);
  }

  for (float offset : {-0.5f, 0.5f}) {
    response.offset = offset;
    CHECK(HAL_GetA301AbsoluteEncoderRangeOffset(a301.handle, &status) ==
          offset);
    REQUIRE(status == 0);
  }
  for (float offset : {-0.75f, 0.75f, std::numeric_limits<float>::quiet_NaN(),
                       std::numeric_limits<float>::infinity(),
                       -std::numeric_limits<float>::infinity()}) {
    response.offset = offset;
    CHECK(HAL_GetA301AbsoluteEncoderRangeOffset(a301.handle, &status) == 0.0);
    CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  }

  response.idleMode = HAL_A301_IDLE_MODE_COAST;
  CHECK(HAL_GetA301IdleMode(a301.handle, &status) == HAL_A301_IDLE_MODE_COAST);
  REQUIRE(status == 0);
  for (uint32_t invalid : {2u, 0xffffffffu}) {
    response.idleMode = invalid;
    CHECK(HAL_GetA301IdleMode(a301.handle, &status) ==
          HAL_A301_IDLE_MODE_COAST);
    CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  }
}

TEST_CASE("A301 drains queued acknowledgements before setting a status period",
          "[hal][a301]") {
  auto can = UseA301CAN();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  // Queue runs of 900 ms and 1000 ms successes at the same timestamp as
  // the controller's rejection of the new request.
  int first = GENERATE(1, 63, 64, 65, 126, 127, 128, 129);
  int second = GENERATE(1, 129);
  CAPTURE(first, second);
  struct State {
    int oldSuccesses;
    int second;
    int requests = 0;
    bool observedEmpty = false;
    bool rejection = false;
  } state{first + second, second};
  CallbackHandle send{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage*, int32_t, int32_t*) {
            if (id != (0x02034c80u | 5)) {
              return;
            }
            auto& s = *static_cast<State*>(param);
            CHECK(s.observedEmpty);
            ++s.requests;
            s.rejection = true;
          },
          &state),
      HALSIM_CancelCanSendMessageCallback,
  };
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& s = *static_cast<State*>(param);
            message->timeStamp = wpi::util::Now();
            if (id == (0x02034880u | 5)) {
              if (!s.oldSuccesses && !s.rejection) {
                s.observedEmpty = true;
                return;
              }
              message->message.dataSize = 5;
              if (s.oldSuccesses) {
                message->message.data[0] = 0;
                StoreU32LE(message->message.data + 1,
                           --s.oldSuccesses >= s.second ? 900 : 1000);
              } else {
                s.rejection = false;
                message->message.data[0] = 1;
                StoreU32LE(message->message.data + 1, 20);
              }
            } else if (id == (0x0203b880u | 5)) {
              message->timeStamp -= 700'000'000;
              message->message.dataSize = 8;
            }
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback,
  };
  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 20, &status);
  REQUIRE(status == HAL_USE_LAST_ERROR);
  HAL_GetLastError(&status);
  CHECK(status == HAL_INCOMPATIBLE_STATE);
  CHECK_FALSE(state.rejection);
  CHECK(state.oldSuccesses == 0);
  CHECK(state.requests == 1);
  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
}

TEST_CASE("A301 times out before sending if the reply queue never empties",
          "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct State {
    bool changing;
    uint32_t reads = 0;
  } state{GENERATE(false, true)};
  CAPTURE(state.changing);
  std::vector<SentFrame> frames;
  auto send = RecordSentFrames(frames);
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            if (id != (0x02033800u | 5)) {
              return;
            }
            auto& s = *static_cast<State*>(param);
            ++s.reads;
            message->timeStamp = wpi::util::Now();
            message->message.dataSize = 8;
            StoreU32LE(message->message.data, s.changing ? s.reads / 2 : 27);
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback,
  };

  HAL_A301FirmwareVersion version{};
  HAL_GetA301FirmwareVersion(motor.handle, &version, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(version.raw == 0);
  CHECK(state.reads > 0);
  CHECK(frames.empty());
}

TEST_CASE("A301 propagates receive failures before and after a request",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 8, "A301Test", &status)};
  REQUIRE(status == 0);
  enum class Failure { FIRST_READ, SECOND_READ, AFTER_SEND };
  struct State {
    Failure failure;
    int reads = 0;
  } state{
      GENERATE(Failure::FIRST_READ, Failure::SECOND_READ, Failure::AFTER_SEND)};
  CAPTURE(state.failure);
  std::vector<SentFrame> frames;
  auto send = RecordSentFrames(frames);
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& state = *static_cast<State*>(param);
            if (++state.reads == 1 && state.failure == Failure::SECOND_READ) {
              message->message.dataSize = 1;
              *status = 0;
            } else if (state.reads == 1 &&
                       state.failure == Failure::AFTER_SEND) {
              *status = HAL_ERR_CANSessionMux_MessageNotFound;
            } else {
              *status = HAL_ERR_CANSessionMux_NotInitialized;
            }
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback};
  HAL_GetA301Inverted(motor.handle, &status);
  CHECK(status == HAL_ERR_CANSessionMux_NotInitialized);
  CHECK(state.reads == (state.failure == Failure::FIRST_READ ? 1 : 2));
  CHECK(frames.size() == (state.failure == Failure::AFTER_SEND ? 1 : 0));
}

TEST_CASE("A301 ignores a late delivery timestamped before the request",
          "[hal][a301]") {
  auto can = UseA301CAN();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  int reads = 0;
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t,
             HAL_CANReceiveMessage* message, int32_t*) {
            int read = ++*static_cast<int*>(param);
            // Leave a gap so the pre-request sample is the only one
            // available on the first poll.
            if (read == 2 || read == 4) {
              message->timeStamp = wpi::util::Now() - (read == 2 ? 1 : 0);
              message->message.dataSize = 1;
              message->message.data[0] = read == 4;
            }
          },
          &reads),
      HALSIM_CancelCanReceiveMessageCallback,
  };
  CHECK(HAL_GetA301Inverted(motor.handle, &status));
  CHECK(status == 0);
  CHECK(reads >= 4);
}

TEST_CASE("A301 send callbacks never wait for a busy configuration transaction",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Request {
    HAL_A301Handle handle;
    std::binary_semaphore polling{0};
    std::binary_semaphore sent{0};
    int firmwareRequests = 0;
    int polls = 0;
    int32_t nestedStatus = 0;
    bool inverted = false;
  } request{motor.handle};
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage*, int32_t, int32_t*) {
            auto& request = *static_cast<Request*>(param);
            if (id == (0x02033800u | HAL_CAN_IS_FRAME_REMOTE | 5)) {
              ++request.firmwareRequests;
            } else if (id == (0x02035c40u | 5)) {
              request.inverted =
                  HAL_GetA301Inverted(request.handle, &request.nestedStatus);
            }
          },
          &request),
      HALSIM_CancelCanSendMessageCallback};
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage*, int32_t* status) {
            auto& request = *static_cast<Request*>(param);
            if (id == (0x02033800u | 5) && ++request.polls == 2) {
              // Hold the first firmware poll until the other send finishes.
              // Abort on timeout so a regression fails instead of hanging.
              request.polling.release();
              if (!request.sent.try_acquire_for(std::chrono::seconds{2})) {
                *status = HAL_INCOMPATIBLE_STATE;
              }
            } else if (id == (0x02035040u | 5)) {
              *status = HAL_ERR_CANSessionMux_InvalidBuffer;
            }
          },
          &request),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t firmwareStatus = 0;
  std::thread reader{[&] {
    HAL_A301FirmwareVersion version{};
    HAL_GetA301FirmwareVersion(motor.handle, &version, &firmwareStatus);
  }};
  bool polling = request.polling.try_acquire_for(std::chrono::seconds{2});
  HAL_SetA301Inverted(motor.handle, true, &status);
  request.sent.release();
  reader.join();
  REQUIRE(polling);
  CHECK(status == 0);
  CHECK(request.nestedStatus == HAL_INCOMPATIBLE_STATE);
  CHECK_FALSE(request.inverted);
  CHECK(request.firmwareRequests > 1);
  CHECK(firmwareStatus == HAL_CAN_TIMEOUT);
}

TEST_CASE("A301 can read firmware again after exhausting its retries",
          "[hal][a301]") {
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  HAL_A301FirmwareVersion version{};
  HAL_GetA301FirmwareVersion(motor.handle, &version, &status);
  REQUIRE(status == HAL_CAN_TIMEOUT);

  PendingReply pending;
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            if (static_cast<PendingReply*>(param)->Take(id)) {
              message->timeStamp = wpi::util::Now();
              message->message.dataSize = 8;
              message->message.data[0] = 27;
            }
          },
          &pending),
      HALSIM_CancelCanReceiveMessageCallback};
  HAL_GetA301FirmwareVersion(motor.handle, &version, &status);
  REQUIRE(status == 0);
  CHECK(version.major == 27);
}

TEST_CASE("A301 rejects nested configuration transactions", "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Request {
    HAL_A301Handle handle;
    bool onSend;
    PendingReply pending;
    int32_t nestedStatus = 0;
    HAL_A301FirmwareVersion version{};

    void ReadFirmware() {
      HAL_GetA301FirmwareVersion(handle, &version, &nestedStatus);
    }
  } request{motor.handle, GENERATE(false, true), {}};
  CAPTURE(request.onSend);
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage*, int32_t, int32_t*) {
            auto& request = *static_cast<Request*>(param);
            if (id == (0x02035440u | 5) && request.onSend) {
              request.ReadFirmware();
            }
          },
          &request),
      HALSIM_CancelCanSendMessageCallback};
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& request = *static_cast<Request*>(param);
            if (!request.pending.Take(id)) {
              return;
            }
            message->timeStamp = wpi::util::Now();
            if (id == (0x02035040u | 5)) {
              if (!request.onSend) {
                request.ReadFirmware();
              }
              message->message.dataSize = 1;
              message->message.data[0] = 1;
            } else if (id == (0x02033800u | 5)) {
              message->message.dataSize = 8;
              message->message.data[0] = 27;
            }
            *status = 0;
          },
          &request),
      HALSIM_CancelCanReceiveMessageCallback};

  CHECK(HAL_GetA301Inverted(motor.handle, &status));
  REQUIRE(status == 0);
  CHECK(request.nestedStatus == HAL_INCOMPATIBLE_STATE);
  CHECK(request.version.raw == 0);
  request.ReadFirmware();
  CHECK(request.nestedStatus == 0);
  CHECK(request.version.major == 27);
}

TEST_CASE("A301 reset during startup cancels the initial setpoint",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  std::vector<SentFrame> frames;
  auto sendCallback = RecordSentFrames(frames);
  struct Startup {
    bool resetOnSend;
    int requests = 0;
    int reads = 0;
  } startup{GENERATE(false, true)};
  CAPTURE(startup.resetOnSend);
  int bus = 3;
  CallbackHandle resetCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage*, int32_t, int32_t*) {
            auto& startup = *static_cast<Startup*>(param);
            if (id == (0x02034400u | 5) && ++startup.requests == 1 &&
                startup.resetOnSend) {
              wpi::hal::HandleBase::ResetGlobalHandles();
            }
          },
          &startup),
      HALSIM_CancelCanSendMessageCallback};
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage*, int32_t*) {
            auto& startup = *static_cast<Startup*>(param);
            // Reset on the first response poll, after the pre-request read.
            if (id == (0x02034000u | 5) && ++startup.reads == 2 &&
                !startup.resetOnSend) {
              wpi::hal::HandleBase::ResetGlobalHandles();
            }
          },
          &startup),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t status = 0;
  A301Handle interrupted{HAL_InitializeA301(bus, 5, "A301Test", &status)};
  CHECK(startup.requests == 1);
  CHECK(startup.reads == (startup.resetOnSend ? 1 : 2));
  CHECK(interrupted.handle == HAL_INVALID_HANDLE);
  CHECK(status == HAL_HANDLE_ERROR);
  auto start = std::find_if(frames.begin(), frames.end(), [](const auto& f) {
    return f.messageId == (0x02030080u | 5) && f.periodMs > 0;
  });
  REQUIRE(start != frames.end());
  CHECK(std::any_of(start, frames.end(), [](const auto& f) {
    return f.messageId == (0x02030080u | 5) &&
           f.periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING;
  }));
  A301Handle reopened{HAL_InitializeA301(bus, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(reopened.handle != HAL_INVALID_HANDLE);
  CHECK(startup.requests == 2);
}

TEST_CASE("A301 can reopen before an old configuration read returns",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  int32_t status = 0;
  struct ReadState {
    A301Handle first{HAL_INVALID_HANDLE};
    A301Handle replacement{HAL_INVALID_HANDLE};
    int reads = 0;
    int32_t reopenStatus = 0;
    std::vector<SentFrame> frames;
  } state;
  state.first.handle = HAL_InitializeA301(0, 9, "A301Test", &status);
  REQUIRE(status == 0);
  auto sendCallback = RecordSentFrames(state.frames);
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage*, int32_t*) {
            auto& state = *static_cast<ReadState*>(param);
            if (id != (0x02035040u | 9) || ++state.reads != 2) {
              return;
            }
            HAL_FreeA301(state.first.handle);
            state.first.handle = HAL_INVALID_HANDLE;
            state.replacement.handle =
                HAL_InitializeA301(0, 9, "A301Test", &state.reopenStatus);
            // The old reader must not cancel the replacement's timer.
            state.frames.clear();
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback};

  HAL_GetA301Inverted(state.first.handle, &status);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(state.reads == 2);
  REQUIRE(state.reopenStatus == 0);
  REQUIRE(state.replacement.handle != HAL_INVALID_HANDLE);
  CHECK(state.frames.empty());
  HAL_SetA301Setpoint(state.replacement.handle, 0.25,
                      HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0, &status);
  CHECK(status == 0);
}

TEST_CASE("A301 stale handles cannot access a replacement motor",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  auto stale = HAL_InitializeA301(0, 3, "A301Test", &status);
  REQUIRE(status == 0);
  HAL_FreeA301(stale);

  A301Handle motor{HAL_InitializeA301(0, 7, "A301Test", &status)};
  REQUIRE(status == 0);
  std::vector<SentFrame> frames;
  auto sendCallback = RecordSentFrames(frames);

  // A caller can be paused between checking closed and entering the HAL.
  HAL_SetA301Setpoint(stale, 80.0, HAL_A301_CONTROL_TYPE_VELOCITY, 0.0,
                      &status);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(HAL_GetA301DeviceId(stale, &status) == -1);
  CHECK(status == HAL_HANDLE_ERROR);
  HAL_FreeA301(stale);
  CHECK(frames.empty());
  CHECK(HAL_GetA301DeviceId(motor.handle, &status) == 7);
  CHECK(status == 0);
}

TEST_CASE("A301 configuration retries share one timeout", "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  std::vector<SentFrame> sent;
  auto record = RecordSentFrames(sent);
  auto start = std::chrono::steady_clock::now();
  CHECK_FALSE(HAL_GetA301Inverted(motor.handle, &status));
  auto elapsed = std::chrono::steady_clock::now() - start;
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(sent.size() > 1);
  // Allow scheduling slack above the 500 ms budget, even with timing paused.
  CHECK(elapsed < std::chrono::seconds{1});
}

TEST_CASE("A301 configuration timeout includes waiting for another request",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Requests {
    std::binary_semaphore started{0};
    std::binary_semaphore finish{0};
    bool released = false;
    int otherSends = 0;
  } requests;
  CallbackHandle callback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage*, int32_t, int32_t*) {
            auto& r = *static_cast<Requests*>(param);
            if (id == 0x02035405) {
              r.started.release();
              r.released = r.finish.try_acquire_for(std::chrono::seconds{2});
            } else {
              ++r.otherSends;
            }
          },
          &requests),
      HALSIM_CancelCanSendMessageCallback};
  int32_t firstStatus = 0;
  std::thread first{[&] { HAL_GetA301IdleMode(motor.handle, &firstStatus); }};
  bool started = requests.started.try_acquire_for(std::chrono::seconds{2});
  auto start = std::chrono::steady_clock::now();
  HAL_GetA301Inverted(motor.handle, &status);
  auto elapsed = std::chrono::steady_clock::now() - start;
  requests.finish.release();
  first.join();
  REQUIRE(started);
  CHECK(firstStatus == HAL_CAN_TIMEOUT);
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(elapsed >= std::chrono::milliseconds{450});
  CHECK(elapsed < std::chrono::seconds{1});
  CHECK(requests.released);
  CHECK(requests.otherSends == 0);
}

TEST_CASE("A301 simulation remembers successful configuration writes per motor",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  A301Handle other{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  HAL_SetA301Inverted(motor.handle, true, &status);
  REQUIRE(status == 0);
  HAL_SetA301IdleMode(motor.handle, HAL_A301_IDLE_MODE_BRAKE, &status);
  REQUIRE(status == 0);
  HAL_SetA301AbsolutePositionContinuousInput(motor.handle, true, &status);
  REQUIRE(status == 0);
  HAL_SetA301AbsoluteEncoderRangeOffset(motor.handle, 0.125, &status);
  REQUIRE(status == 0);
  std::vector<SentFrame> sent;
  auto record = RecordSentFrames(sent);
  auto checkConfig = [&](HAL_A301Handle handle, HAL_A301IdleMode idle,
                         HAL_Bool inverted, HAL_Bool continuous,
                         double offset) {
    CHECK(HAL_GetA301IdleMode(handle, &status) == idle);
    CHECK(status == 0);
    CHECK(HAL_GetA301Inverted(handle, &status) == inverted);
    CHECK(status == 0);
    CHECK(HAL_GetA301AbsolutePositionContinuousInput(handle, &status) ==
          continuous);
    CHECK(status == 0);
    CHECK(HAL_GetA301AbsoluteEncoderRangeOffset(handle, &status) == offset);
    CHECK(status == 0);
  };
  checkConfig(motor.handle, HAL_A301_IDLE_MODE_BRAKE, true, true, 0.125);
  checkConfig(other.handle, HAL_A301_IDLE_MODE_COAST, false, false, 0.0);
  CHECK(sent.empty());

  SECTION("failed write") {
    CallbackHandle reject{
        HALSIM_RegisterCanSendMessageCallback(
            [](const char*, void*, int32_t, uint32_t, const HAL_CANMessage*,
               int32_t, int32_t* status) { *status = HAL_CAN_BUFFER_OVERRUN; },
            nullptr),
        HALSIM_CancelCanSendMessageCallback};
    HAL_SetA301Inverted(motor.handle, false, &status);
    CHECK(status == HAL_CAN_BUFFER_OVERRUN);
    HAL_SetA301IdleMode(motor.handle, HAL_A301_IDLE_MODE_COAST, &status);
    CHECK(status == HAL_CAN_BUFFER_OVERRUN);
    HAL_SetA301AbsolutePositionContinuousInput(motor.handle, false, &status);
    CHECK(status == HAL_CAN_BUFFER_OVERRUN);
    HAL_SetA301AbsoluteEncoderRangeOffset(motor.handle, 0.25, &status);
    CHECK(status == HAL_CAN_BUFFER_OVERRUN);
    checkConfig(motor.handle, HAL_A301_IDLE_MODE_BRAKE, true, true, 0.125);
  }
  SECTION("reset") {
    auto reset =
        GENERATE(HAL_ResetA301SafeParameters, HAL_CompleteA301FactoryReset);
    reset(motor.handle, &status);
    REQUIRE(status == 0);
    checkConfig(motor.handle,
                reset == HAL_ResetA301SafeParameters ? HAL_A301_IDLE_MODE_BRAKE
                                                     : HAL_A301_IDLE_MODE_COAST,
                false, false, 0.0);
    CHECK(sent.empty());
  }
}

TEST_CASE("A301 simulation keeps status periods locally", "[hal][a301]") {
  HAL_Initialize();
  std::vector<SentFrame> sent;
  auto record = RecordSentFrames(sent);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  A301Handle other{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  constexpr std::array defaults{10, 50, 20, 20};
  constexpr std::array periods{0, 100, 500, 2000};
  for (size_t i = 0; i < periods.size(); ++i) {
    auto frame = static_cast<HAL_A301PeriodicFrame>(i);
    HAL_SetA301StatusFramePeriod(motor.handle, frame, periods[i], &status);
    REQUIRE(status == 0);
  }
  for (size_t i = 0; i < periods.size(); ++i) {
    auto frame = static_cast<HAL_A301PeriodicFrame>(i);
    CHECK(HAL_GetA301StatusFramePeriod(motor.handle, frame, &status) ==
          std::min(periods[i], 1000));
    CHECK(status == 0);
    CHECK(HAL_GetA301StatusFramePeriod(other.handle, frame, &status) ==
          defaults[i]);
    CHECK(status == 0);
  }
  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_1, -1, &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  CHECK(HAL_GetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_1,
                                     &status) == 100);
  CHECK(status == 0);
  auto invalid = static_cast<HAL_A301PeriodicFrame>(4);
  HAL_SetA301StatusFramePeriod(motor.handle, invalid, 20, &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  HAL_GetA301StatusFramePeriod(motor.handle, invalid, &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  CHECK(std::none_of(sent.begin(), sent.end(), [](const auto& frame) {
    return frame.periodMs == HAL_CAN_SEND_PERIOD_NO_REPEAT;
  }));
}

TEST_CASE(
    "A301 skips a factory reset if the pre-send drain exceeds the deadline",
    "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  std::vector<SentFrame> sent;
  auto record = RecordSentFrames(sent);
  bool delayed = false;
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage*, int32_t*) {
            auto& delayed = *static_cast<bool*>(param);
            if (id == 0x02033085 && !delayed) {
              delayed = true;
              // The first read reports an empty queue after the 500 ms budget.
              std::this_thread::sleep_for(std::chrono::milliseconds{550});
            }
          },
          &delayed),
      HALSIM_CancelCanReceiveMessageCallback};
  HAL_CompleteA301FactoryReset(motor.handle, &status);
  CHECK(delayed);
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(sent.empty());
}

TEST_CASE("A301 resets require a successful acknowledgement", "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  auto can = UseA301CAN();
  A301Handle motor{HAL_InitializeA301(1, 5, "A301Test", &status)};
  REQUIRE(status == 0);

  bool factory = GENERATE(false, true);
  CAPTURE(factory);
  auto reset =
      factory ? HAL_CompleteA301FactoryReset : HAL_ResetA301SafeParameters;
  struct Response {
    PendingReply pending;
    uint32_t id = 0;
    uint8_t result = 0;
    uint8_t size = 1;
    bool drop = false;
  } response;
  int32_t expected = 0;
  SECTION("controller result") {
    response.result = GENERATE(0, 1, 2, 255);
    CAPTURE(response.result);
    expected = response.result == 0 ? 0 : HAL_INCOMPATIBLE_STATE;
  }
  SECTION("malformed reply") {
    response.size = 2;
    expected = HAL_ERR_CANSessionMux_InvalidBuffer;
  }
  SECTION("lost reply") {
    response.drop = true;
    expected = HAL_CAN_TIMEOUT;
  }
  CallbackHandle receive{HALSIM_RegisterCanReceiveMessageCallback(
                             [](const char*, void* param, int32_t, uint32_t id,
                                HAL_CANReceiveMessage* message, int32_t*) {
                               auto& r = *static_cast<Response*>(param);
                               message->timeStamp = wpi::util::Now();
                               if (id == 0x0203b805u) {
                                 message->message.dataSize = 8;
                               } else if (r.pending.Take(id)) {
                                 if (id == 0x02034805u) {
                                   // Acknowledge disabling Status 0.
                                   message->message.dataSize = 5;
                                   return;
                                 }
                                 r.id = id;
                                 if (!r.drop) {
                                   message->message.dataSize = r.size;
                                   message->message.data[0] = r.result;
                                 }
                               }
                             },
                             &response),
                         HALSIM_CancelCanReceiveMessageCallback};
  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_0, 0, &status);
  REQUIRE(status == 0);
  CHECK_FALSE(HAL_IsA301Connected(motor.handle, &status));

  std::vector<SentFrame> sent;
  auto record = RecordSentFrames(sent);
  reset(motor.handle, &status);
  CHECK(status == expected);
  REQUIRE(sent.size() == 1);
  CHECK(sent[0].busId == 1);
  CHECK(sent[0].periodMs == HAL_CAN_SEND_PERIOD_NO_REPEAT);
  CHECK(sent[0].messageId == (factory ? 0x02033485u : 0x02033445u));
  CHECK(sent[0].message.dataSize == 2);
  CHECK(sent[0].message.data[0] == (factory ? 0x2d : 0xc4));
  CHECK(sent[0].message.data[1] == (factory ? 0x74 : 0x8d));
  CHECK(response.id == (factory ? 0x02033085u : 0x02033045u));

  // Only an acknowledged reset should restore the default Status 0 period.
  CHECK((HAL_IsA301Connected(motor.handle, &status) != 0) == (expected == 0));
  CHECK(status == 0);
  reset(HAL_INVALID_HANDLE, &status);
  CHECK(status == HAL_HANDLE_ERROR);
}

TEST_CASE("A301 status frame periods", "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  bool pauseTiming = GENERATE(false, true);
  CAPTURE(pauseTiming);
  auto timing = PauseTimingIf(pauseTiming);
  std::vector<SentFrame> sentFrames;
  struct Response {
    PendingReply pending;
    uint32_t messageId = 0;
    uint8_t result = 0;
    uint8_t setSize = 5;
    uint32_t period = 1000;
    uint32_t readback = 1000;
    bool answerGet = true;
    bool rejectDuringReadback = false;
  } response;
  auto sendCallback = RecordSentFrames(sentFrames);
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t messageId,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto response = static_cast<Response*>(param);
            message->timeStamp = wpi::util::Now();
            if (messageId == (0x0203b880u | 5)) {
              message->timeStamp -= 600'000'000;
              message->message.dataSize = 8;
            } else if (!response->pending.Take(messageId)) {
              return;
            } else if ((messageId & ~0xffu) == 0x02034800) {
              if (response->rejectDuringReadback && response->result != 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds{25});
              }
              message->message.dataSize = response->setSize;
              message->message.data[0] = response->result;
              StoreU32LE(message->message.data + 1, response->period);
            } else if ((messageId & ~0xffu) == 0x02034000 &&
                       response->answerGet) {
              message->message.dataSize = 4;
              StoreU32LE(message->message.data, response->readback);
              if (response->rejectDuringReadback) {
                response->pending.id = 0x02034880u | 5;
                response->result = 1;
              }
            } else {
              return;
            }
            response->messageId = messageId;
            *status = 0;
          },
          &response),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t status = 0;
  A301Handle a301{HAL_InitializeA301(1, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  for (uint32_t i = 0; i < 4; ++i) {
    auto frame = static_cast<HAL_A301PeriodicFrame>(i);
    sentFrames.clear();
    HAL_SetA301StatusFramePeriod(a301.handle, frame, 256, &status);
    REQUIRE(status == 0);
    REQUIRE(sentFrames.size() == 2);
    CHECK(sentFrames[0].messageId == ((0x02034c00u + i * 0x40) | 5));
    CHECK(sentFrames[0].message.dataSize == 4);
    CHECK(sentFrames[0].message.data[0] == 0);
    CHECK(sentFrames[0].message.data[1] == 1);
    CHECK(sentFrames[0].message.data[2] == 0);
    CHECK(sentFrames[0].message.data[3] == 0);
    CHECK(sentFrames[1].messageId == ((0x02034400u + i * 0x40) | 5));
    CHECK(response.messageId == ((0x02034000u + i * 0x40) | 5));
  }

  // The controller accepted 1000 ms instead of the requested 256 ms.
  HAL_A301PeriodicStatus2 frame2{};
  HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
  REQUIRE(status == 0);

  // A matching acknowledgement needs no GET.
  sentFrames.clear();
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 1000, &status);
  REQUIRE(status == 0);
  REQUIRE(sentFrames.size() == 1);

  // An old success and the GET can agree because the controller rejected
  // the new SET. Even a slow read of that rejection must take precedence.
  response.rejectDuringReadback = true;
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 20, &status);
  REQUIRE(status == HAL_USE_LAST_ERROR);
  HAL_GetLastError(&status);
  CHECK(status == HAL_INCOMPATIBLE_STATE);
  CHECK(response.pending.id == 0);
  response.rejectDuringReadback = false;
  response.result = 0;

  // A late success for an unrelated period must not replace the last
  // confirmed value when the readback fails or contradicts both periods.
  response.period = 125;
  response.readback = 50;
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 20, &status);
  REQUIRE(status == HAL_USE_LAST_ERROR);
  HAL_GetLastError(&status);
  CHECK(status == HAL_INCOMPATIBLE_STATE);
  response.readback = 1001;
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 20, &status);
  CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  response.answerGet = false;
  sentFrames.clear();
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 20, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  CHECK(sentFrames.size() == 2);
  response.answerGet = true;
  response.readback = 125;
  response.result = 1;
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 0, &status);
  REQUIRE(status == HAL_USE_LAST_ERROR);
  HAL_GetLastError(&status);
  CHECK(status == HAL_INCOMPATIBLE_STATE);

  status = 0;
  response.result = 0;
  response.setSize = 6;
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 125, &status);
  CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);

  // Rejected and malformed replies must leave the previous timeout intact.
  status = 0;
  HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
  REQUIRE(status == 0);
  // Now the readback confirms the requested value despite an old success.
  response.setSize = 5;
  response.period = 1000;
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 125, &status);
  REQUIRE(status == 0);
  HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  for (uint32_t i = 0; i < 4; ++i) {
    auto frame = static_cast<HAL_A301PeriodicFrame>(i);
    sentFrames.clear();
    CHECK(HAL_GetA301StatusFramePeriod(a301.handle, frame, &status) == 125);
    REQUIRE(status == 0);
    REQUIRE(sentFrames.size() == 1);
    CHECK(sentFrames[0].messageId == ((0x02034400u + i * 0x40) | 5));
    CHECK(sentFrames[0].message.dataSize == 0);
    CHECK(response.messageId == ((0x02034000u + i * 0x40) | 5));
  }

  // The 600 ms old frame now exceeds the 500 ms minimum timeout.
  HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
  CHECK(status == HAL_CAN_TIMEOUT);

  for (uint32_t period : {1001u, 0x7fffffffu, 0xffffffffu}) {
    CAPTURE(period);
    response.period = period;
    response.readback = period;
    HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 20, &status);
    CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
    HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
    CHECK(status == HAL_CAN_TIMEOUT);
    CHECK(HAL_GetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2,
                                       &status) == 0);
    CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
    HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
    CHECK(status == HAL_CAN_TIMEOUT);
  }
  response.readback = 0;
  CHECK(HAL_GetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, &status) ==
        0);
  CHECK(status == 0);
}

TEST_CASE("A301 honors a rejection that follows or overwrites a late success",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  auto timing = PauseTimingIf(true);
  // Open after CAN has reset, while the global reset is still visiting
  // other resources. The motor stays open and replies can still arrive.
  struct OpenAfterCAN final : wpi::hal::HandleBase {
    A301Handle motor{HAL_INVALID_HANDLE};
    int32_t status = 0;

    void ResetHandles() override {
      motor.handle = HAL_InitializeA301(0, 5, "A301Test", &status);
    }
  } open;
  int32_t status = 0;
  {
    A301Handle first{HAL_InitializeA301(0, 5, "A301Test", &status)};
    REQUIRE(status == 0);
  }
  wpi::hal::HandleBase::ResetGlobalHandles();
  REQUIRE(open.status == 0);
  auto& motor = open.motor;

  struct State {
    PendingReply pending;
    bool overwritten;
    int writes = 0;
    bool rejection = false;
  } state{{}, GENERATE(false, true)};
  CAPTURE(state.overwritten);
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& s = *static_cast<State*>(param);
            message->timeStamp = wpi::util::Now();
            auto& packet = message->message;
            if (id == (0x0203b880u | 5)) {
              message->timeStamp -= 700'000'000;
              packet.dataSize = 8;
              return;
            }
            if (id != (0x02034880u | 5)) {
              return;
            }
            if (s.pending.Take(id)) {
              if (++s.writes == 1) {
                return;  // First write times out. The retry sees one success.
              }
              s.rejection = s.writes >= 3;
              // The last success and the rejection share a CAN ID. They may
              // arrive on separate reads or the rejection may overwrite it.
              if (!s.rejection || !s.overwritten) {
                packet.dataSize = 5;
                StoreU32LE(packet.data + 1, 1000);
                return;
              }
            }
            if (s.rejection) {
              s.rejection = false;
              packet.dataSize = 5;
              packet.data[0] = 1;
            }
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback};
  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 1000, &status);
  REQUIRE(status == 0);
  REQUIRE(state.writes == 2);

  bool reopen = GENERATE(false, true);
  CAPTURE(reopen);
  if (reopen) {
    HAL_FreeA301(motor.handle);
    motor.handle = HAL_InitializeA301(0, 5, "A301Test", &status);
    REQUIRE(status == 0);
  }
  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 20, &status);
  REQUIRE(status == HAL_USE_LAST_ERROR);
  HAL_GetLastError(&status);
  CHECK(status == HAL_INCOMPATIBLE_STATE);
  CHECK(state.writes == 3);
  CHECK_FALSE(state.rejection);
  // A rejection preserves the first handle's 1000 ms period, or the
  // reopened handle's default when its startup queries went unanswered.
  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == (reopen ? HAL_CAN_TIMEOUT : 0));
}

TEST_CASE("A301 handles a missing startup reply before reading the new period",
          "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  int32_t status = 0;
  // The controller does not answer any startup queries in time.
  A301Handle motor{HAL_InitializeA301(0, 10, "A301Test", &status)};
  REQUIRE(status == 0);
  struct State {
    PendingReply pending;
    bool late;
    int requests = 0;
    bool fresh = false;
  } state{{}, GENERATE(false, true)};
  CAPTURE(state.late);
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& s = *static_cast<State*>(param);
            message->timeStamp = wpi::util::Now();
            auto& packet = message->message;
            if (id == (0x02034880u | 10) && s.pending.Take(id)) {
              packet.dataSize = 5;
              StoreU32LE(packet.data + 1, 20);
            } else if (id == (0x02034080u | 10)) {
              if (s.pending.Take(id)) {
                ++s.requests;
                s.fresh = true;
                if (s.late && s.requests == 1) {
                  packet.dataSize = 4;
                  StoreU32LE(packet.data, 1000);
                  return;
                }
              }
              if (s.fresh) {
                s.fresh = false;
                packet.dataSize = 4;
                StoreU32LE(packet.data, 20);
              }
            }
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback};
  HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 20, &status);
  REQUIRE(status == 0);
  CHECK(HAL_GetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2,
                                     &status) == 20);
  CHECK(status == 0);
  CHECK_FALSE(state.fresh);
  // Missing and overwritten startup replies must not cost another request.
  CHECK(state.requests == 1);
  for (int i = 0; i < 3; ++i) {
    int before = state.requests;
    CHECK(HAL_GetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2,
                                       &status) == 20);
    REQUIRE(status == 0);
    CHECK(state.requests - before == 1);
  }
}

TEST_CASE("A301 probes all status periods on every open", "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  int32_t status = 0;
  {
    A301Handle first{HAL_InitializeA301(0, 13, "A301Test", &status)};
    REQUIRE(status == 0);
  }
  bool reset = GENERATE(false, true);
  CAPTURE(reset);
  if (reset) {
    wpi::hal::HandleBase::ResetGlobalHandles();
    HALSIM_ResetAllSimData();
    HALSIM_SetSimDeviceEnabled("A301", false);
  }

  struct Controller {
    PendingReply pending;
    std::array<int, 4> queries{};
  } controller;
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t*) {
            auto& c = *static_cast<Controller*>(param);
            message->timeStamp = wpi::util::Now();
            if (id == (0x0203b880u | 13)) {
              message->timeStamp -= 700'000'000;
              message->message.dataSize = 8;
            } else if ((id & ~0xffu) == 0x02034000 && c.pending.Take(id)) {
              ++c.queries[(id >> 6) & 3];
              message->message.dataSize = 4;
              StoreU32LE(message->message.data, 1000);
            }
          },
          &controller),
      HALSIM_CancelCanReceiveMessageCallback};
  A301Handle reopened{HAL_InitializeA301(0, 13, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(controller.queries == std::array{1, 1, 1, 1});
  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(reopened.handle, &frame, &status);
  CHECK(status == 0);
}

TEST_CASE("A301 status period cache follows the controller", "[hal][a301]") {
  HAL_Initialize();
  auto can = UseA301CAN();
  struct Controller {
    PendingReply pending;
    uint32_t period = 20;
    bool delayAck = false;
  } controller;
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage* message, int32_t periodMs, int32_t*) {
            if (id == (0x02034c80u | 5) && periodMs == 0) {
              static_cast<Controller*>(param)->period =
                  message->data[0] | (message->data[1] << 8);
            }
          },
          &controller),
      HALSIM_CancelCanSendMessageCallback};
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& controller = *static_cast<Controller*>(param);
            message->timeStamp = wpi::util::Now();
            if (id == (0x0203b880u | 5)) {
              message->timeStamp -= 600'000'000;
              message->message.dataSize = 8;
            } else if (!controller.pending.Take(id)) {
              return;
            } else if (id == (0x02034080u | 5)) {
              message->message.dataSize = 4;
              StoreU32LE(message->message.data, controller.period);
            } else if (id == (0x02034880u | 5)) {
              if (controller.delayAck) {
                std::this_thread::sleep_for(std::chrono::milliseconds{25});
              }
              message->message.dataSize = 5;
              message->message.data[0] = 0;
              StoreU32LE(message->message.data + 1, controller.period);
            } else {
              return;
            }
            *status = 0;
          },
          &controller),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t status = 0;
  A301Handle first{HAL_InitializeA301(2, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  HAL_A301PeriodicStatus2 frame{};
  SECTION("a slow acknowledgement uses the configuration timeout") {
    // One receive takes longer than the 20 ms pre-send drain budget.
    controller.delayAck = true;
    std::vector<SentFrame> frames;
    auto sent = RecordSentFrames(frames);
    HAL_SetA301StatusFramePeriod(first.handle, HAL_A301_STATUS_2, 1000,
                                 &status);
    REQUIRE(status == 0);
    CHECK(frames.size() == 1);
    HAL_GetA301PeriodicStatus2(first.handle, &frame, &status);
    CHECK(status == 0);
  }
  SECTION("reopening a controller with a retained period") {
    HAL_GetA301PeriodicStatus2(first.handle, &frame, &status);
    CHECK(status == HAL_CAN_TIMEOUT);
    CHECK_FALSE(HAL_IsA301Connected(first.handle, &status));
    HAL_SetA301StatusFramePeriod(first.handle, HAL_A301_STATUS_2, 1000,
                                 &status);
    REQUIRE(status == 0);
    HAL_FreeA301(first.handle);
    first.handle = HAL_INVALID_HANDLE;
    A301Handle reopened{HAL_InitializeA301(2, 5, "A301Test", &status)};
    REQUIRE(status == 0);
    HAL_GetA301PeriodicStatus2(reopened.handle, &frame, &status);
    CHECK(status == 0);
    CHECK(HAL_IsA301Connected(reopened.handle, &status));
  }
  SECTION("concurrent setters agree with the last accepted period") {
    // After both writes complete, a 600 ms old frame should only be valid
    // when the 1000 ms period won. Check before allowing the next pair.
    std::array<int32_t, 2> results{};
    int mismatches = 0;
    auto checkPeriod = [&]() noexcept {
      HAL_GetA301PeriodicStatus2(first.handle, &frame, &status);
      if (results[0] != 0 || results[1] != 0 ||
          status != (controller.period == 1000 ? 0 : HAL_CAN_TIMEOUT)) {
        ++mismatches;
      }
    };
    std::barrier sync{2, checkPeriod};
    auto setPeriod = [&](int index, int periodMs) {
      for (int i = 0; i < 1000; ++i) {
        HAL_SetA301StatusFramePeriod(first.handle, HAL_A301_STATUS_2, periodMs,
                                     &results[index]);
        sync.arrive_and_wait();
      }
    };
    std::thread other{setPeriod, 0, 100};
    setPeriod(1, 1000);
    other.join();
    CHECK(mismatches == 0);
  }
}

TEST_CASE("A301 device ID detection", "[hal][a301]") {
  HAL_Initialize();
  struct DetectionData {
    int32_t busId = -1;
    uint32_t messageId = 0;
    uint32_t messageIdMask = 0;
    uint32_t statusId = 0;
    int samples = 0;
    std::chrono::steady_clock::time_point nextFrame{};
  } detection;
  CallbackHandle openCallback{
      HALSIM_RegisterCanOpenStreamCallback(
          [](const char*, void* param, HAL_CANStreamHandle* streamHandle,
             int32_t busId, uint32_t messageId, uint32_t messageIdMask,
             uint32_t, int32_t* status) {
            auto data = static_cast<DetectionData*>(param);
            data->busId = busId;
            data->messageId = messageId;
            data->messageIdMask = messageIdMask;
            *streamHandle = 301;
            *status = 0;
          },
          &detection),
      HALSIM_CancelCanOpenStreamCallback};
  CallbackHandle readCallback{
      HALSIM_RegisterCanReadStreamCallback(
          [](const char*, void* param, HAL_CANStreamHandle streamHandle,
             HAL_CANStreamMessage* messages, uint32_t, uint32_t* messagesRead,
             int32_t* status) {
            CHECK(streamHandle == 301);
            auto data = static_cast<DetectionData*>(param);
            if (std::chrono::steady_clock::now() < data->nextFrame) {
              *messagesRead = 0;
              *status = 0;
              return;
            }
            // A simulated backend may also deliver frames outside the mask.
            // Neither a request nor a malformed status identifies a motor.
            messages[0].message.message.dataSize = 8;
            switch (++data->samples) {
              case 1:
                messages[0].messageId = HAL_CAN_IS_FRAME_REMOTE | 0x0203b801u;
                break;
              case 2:
                messages[0].messageId = 0x0203b802u;
                messages[0].message.message.dataSize = 1;
                break;
              case 3:
                messages[0].messageId = 0x0203b903u;
                break;
              default:
                messages[0].messageId = data->statusId | 17;
                break;
            }
            *messagesRead = 1;
            *status = HAL_ERR_CANSessionMux_SessionOverrun;
          },
          &detection),
      HALSIM_CancelCanReadStreamCallback};

  int32_t status = 0;
  for (uint32_t id : {0x0203b800u, 0x0203b840u, 0x0203b880u, 0x0203b8c0u}) {
    CAPTURE(id);
    detection.statusId = id;
    detection.samples = 0;
    CHECK(HAL_DetectA301DeviceId(5, &status) == 17);
    REQUIRE(status == 0);
    CHECK(detection.busId == 5);
    CHECK(detection.messageId == 0x0203b800);
    CHECK(detection.messageIdMask == 0xffffff00u);
    CHECK(detection.samples == 4);
  }

  // Only status 3 is enabled, at its maximum period.
  detection.nextFrame =
      std::chrono::steady_clock::now() + std::chrono::milliseconds{1000};
  std::vector<SentFrame> frames;
  auto sendCallback = RecordSentFrames(frames);
  A301Handle motor{HAL_InitializeA301(24, 3, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(detection.busId == 24);
  CHECK(HAL_GetA301DeviceId(motor.handle, &status) == 17);
  CHECK(HAL_GetA301BusId(motor.handle, &status) == 24);
  REQUIRE_FALSE(frames.empty());
  for (const auto& frame : frames) {
    CHECK((frame.messageId & 0x3f) == 17);
  }

  A301Handle duplicate{HAL_InitializeA301(24, 4, "duplicate", &status)};
  CHECK(duplicate.handle == HAL_INVALID_HANDLE);
  REQUIRE(status == HAL_USE_LAST_ERROR);
  HAL_GetLastError(&status);
  CHECK(status == HAL_RESOURCE_IS_ALLOCATED);

  // A reset after detection must not start a motor in the new simulation.
  CallbackHandle resetOnClose{HALSIM_RegisterCanCloseStreamCallback(
                                  [](const char*, void*, HAL_CANStreamHandle) {
                                    wpi::hal::HandleBase::ResetGlobalHandles();
                                  },
                                  nullptr),
                              HALSIM_CancelCanCloseStreamCallback};
  frames.clear();
  A301Handle interrupted{HAL_InitializeA301(5, 3, "A301Test", &status)};
  CHECK(interrupted.handle == HAL_INVALID_HANDLE);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(std::none_of(frames.begin(), frames.end(),
                     [](const auto& frame) { return frame.busId == 5; }));
}

TEST_CASE("A301 bus and device allocation", "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  // Without a detection stream, use the requested ID on every Motioncore bus.
  for (int bus = 5; bus < 25; ++bus) {
    CAPTURE(bus);
    A301Handle motor{HAL_InitializeA301(bus, 42, "A301Test", &status)};
    REQUIRE(status == 0);
    CHECK(HAL_GetA301DeviceId(motor.handle, &status) == 42);
    CHECK(HAL_GetA301BusId(motor.handle, &status) == bus);
  }

  for (int bus : {-1, 25}) {
    CHECK(HAL_DetectA301DeviceId(bus, &status) == -1);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
    A301Handle motor{HAL_InitializeA301(bus, 3, "A301Test", &status)};
    CHECK(motor.handle == HAL_INVALID_HANDLE);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  }
  for (int id : {-1, 63}) {
    A301Handle motor{HAL_InitializeA301(0, id, "A301Test", &status)};
    CHECK(motor.handle == HAL_INVALID_HANDLE);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  }

  A301Handle first{HAL_InitializeA301(0, 3, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(HAL_GetA301DeviceId(HAL_INVALID_HANDLE, &status) == -1);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(HAL_GetA301DeviceId(first.handle, &status) == 3);
  CHECK(status == 0);
  A301Handle second{HAL_InitializeA301(1, 3, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(first.handle != second.handle);
}

TEST_CASE("A301 cannot open a new device from a global reset callback",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct State {
    bool attempted = false;
    int32_t status = 0;
    A301Handle nested{HAL_INVALID_HANDLE};
  } state;
  CallbackHandle callback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
             int32_t periodMs, int32_t*) {
            auto& state = *static_cast<State*>(param);
            if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING &&
                !state.attempted) {
              state.attempted = true;
              state.nested.handle =
                  HAL_InitializeA301(0, 6, "nested", &state.status);
            }
          },
          &state),
      HALSIM_CancelCanSendMessageCallback};
  wpi::hal::HandleBase::ResetGlobalHandles();
  REQUIRE(state.attempted);
  CHECK(state.nested.handle == HAL_INVALID_HANDLE);
  CHECK(state.status == HAL_HANDLE_ERROR);
  A301Handle reopened{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  HAL_SetA301Setpoint(reopened.handle, 0.25, HAL_A301_CONTROL_TYPE_DUTY_CYCLE,
                      0.0, &status);
  CHECK(status == 0);
}

TEST_CASE("A301 switches and closes leave another sender's timer alone",
          "[hal][a301]") {
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  constexpr uint32_t DUTY = 0x02030080u | 6;
  constexpr uint32_t VELOCITY = 0x02030000u | 6;
  HAL_CANMessage message{};
  message.dataSize = 8;
  HAL_CAN_SendMessage(0, DUTY, &message, 10, &status);
  REQUIRE(status == 0);
  std::vector<SentFrame> frames;
  auto callback = RecordSentFrames(frames);
  HAL_SetA301Setpoint(motor.handle, 125.0, HAL_A301_CONTROL_TYPE_VELOCITY, 0.0,
                      &status);
  REQUIRE(status == 0);
  HAL_FreeA301(motor.handle);
  REQUIRE(frames.size() == 2);
  CHECK(frames[0].messageId == VELOCITY);
  CHECK(frames[0].periodMs == 20);
  CHECK(frames[1].messageId == VELOCITY);
  CHECK(frames[1].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);
}

TEST_CASE("A301 allocation is released by a global handle reset",
          "[hal][a301]") {
  HAL_Initialize();
  std::vector<SentFrame> sentFrames;
  auto sendCallback = RecordSentFrames(sentFrames);

  int32_t status = 0;
  HAL_A301Handle first = HAL_InitializeA301(0, 6, "A301Test", &status);
  REQUIRE(status == 0);
  REQUIRE(first != HAL_INVALID_HANDLE);

  sentFrames.clear();
  wpi::hal::HandleBase::ResetGlobalHandles();
  REQUIRE(sentFrames.size() == 1);
  CHECK(sentFrames[0].messageId == (0x02030080u | 6));
  CHECK(sentFrames[0].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);

  A301Handle second{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(second.handle != HAL_INVALID_HANDLE);
}

}  // namespace
