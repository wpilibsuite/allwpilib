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

struct DelayedReply {
  PendingReply pending;
  int64_t cachedTime = wpi::util::Now();
  int polls = 0;

  // Return the cached frame until the second poll after the request.
  bool Ready(uint32_t messageId) {
    return pending.id == messageId && ++polls >= 2;
  }
};

struct A301Handle {
  HAL_A301Handle handle;

  ~A301Handle() { HAL_FreeA301(handle); }
};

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

  data.startStatus = HAL_ERR_CANSessionMux_NotInitialized;
  CHECK(HAL_InitializeA301(0, 5, "A301Test", &status) == HAL_INVALID_HANDLE);
  CHECK(status == HAL_ERR_CANSessionMux_NotInitialized);
  CHECK(data.starts == 1);

  data.startStatus = HAL_INCOMPATIBLE_STATE;
  A301Handle rejected{HAL_InitializeA301(0, 5, "A301Test", &status)};
  CHECK(rejected.handle == HAL_INVALID_HANDLE);
  CHECK(status == HAL_INCOMPATIBLE_STATE);
  CHECK(data.starts == 2);

  // All failures release the allocation. A transient stop error is retried.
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

TEST_CASE("A301 rejects nested setpoint changes during a transition",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);

  struct Transition {
    HAL_A301Handle handle;
    bool onStop;
    bool attempted = false;
    int32_t nestedStatus = 0;
  } transition{motor.handle, GENERATE(false, true)};
  CAPTURE(transition.onStop);
  std::vector<SentFrame> frames;
  auto record = RecordSentFrames(frames);
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
             int32_t periodMs, int32_t*) {
            auto& t = *static_cast<Transition*>(param);
            bool stopping = periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING;
            if (!t.attempted && stopping == t.onStop) {
              t.attempted = true;
              HAL_SetA301Setpoint(t.handle, 5.0, HAL_A301_CONTROL_TYPE_CURRENT,
                                  0.0, &t.nestedStatus);
            }
          },
          &transition),
      HALSIM_CancelCanSendMessageCallback};

  HAL_SetA301Setpoint(motor.handle, 125.0, HAL_A301_CONTROL_TYPE_VELOCITY, 0.0,
                      &status);
  REQUIRE(status == 0);
  CHECK(transition.attempted);
  CHECK(transition.nestedStatus == HAL_INCOMPATIBLE_STATE);
  HAL_SetA301Setpoint(motor.handle, 0.0, HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0,
                      &status);
  REQUIRE(status == 0);
  // Exactly two stop/start pairs. No current frame can be left repeating.
  REQUIRE(frames.size() == 4);
  CHECK(frames[0].messageId == (0x02030080u | 5));
  CHECK(frames[0].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);
  CHECK(frames[1].messageId == (0x02030000u | 5));
  CHECK(frames[1].periodMs == 20);
  CHECK(frames[2].messageId == frames[1].messageId);
  CHECK(frames[2].periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING);
  CHECK(frames[3].messageId == frames[0].messageId);
  CHECK(frames[3].periodMs == 20);
  CHECK(LoadFloatLE(frames[3].message.data) == 0.0f);
}

TEST_CASE("A301 send callbacks can read status and close the controller",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct SendData {
    HAL_A301Handle handle;
    int32_t readStatus = 0;
    bool closed = false;
    int starts = 0;
  } data{motor.handle};
  CallbackHandle sendCallback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage*, int32_t periodMs, int32_t*) {
            auto& data = *static_cast<SendData*>(param);
            if (id == (0x02035c40u | 5)) {
              HAL_A301PeriodicStatus2 frame{};
              HAL_GetA301PeriodicStatus2(data.handle, &frame, &data.readStatus);
            } else if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING &&
                       !data.closed) {
              data.closed = true;
              HAL_FreeA301(data.handle);
            } else if (periodMs > 0) {
              ++data.starts;
            }
          },
          &data),
      HALSIM_CancelCanSendMessageCallback};

  HAL_SetA301Inverted(motor.handle, true, &status);
  REQUIRE(status == 0);
  CHECK(data.readStatus == HAL_ERR_CANSessionMux_MessageNotFound);

  // Closing during the stop must also prevent the replacement setpoint.
  HAL_SetA301Setpoint(motor.handle, 80.0, HAL_A301_CONTROL_TYPE_VELOCITY, 0.0,
                      &status);
  CHECK(data.closed);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(data.starts == 0);
}

TEST_CASE("A301 callbacks can close a controller with an active send",
          "[hal][a301]") {
  using namespace std::chrono_literals;
  HAL_Initialize();
  int32_t status = 0;
  A301Handle source{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  A301Handle target{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  struct State {
    HAL_A301Handle target;
    bool reset;
    std::binary_semaphore sending{0};
    std::binary_semaphore closed{0};
    bool closedDuringSend = false;
    int stops = 0;
  } state{target.handle, GENERATE(false, true)};
  CAPTURE(state.reset);
  {
    CallbackHandle callback{
        HALSIM_RegisterCanSendMessageCallback(
            [](const char*, void* param, int32_t, uint32_t id,
               const HAL_CANMessage*, int32_t periodMs, int32_t*) {
              auto& s = *static_cast<State*>(param);
              if (id == (0x02030080u | 6)) {
                if (periodMs > 0) {
                  s.sending.release();
                  s.closedDuringSend = s.closed.try_acquire_for(2s);
                } else if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
                  ++s.stops;
                }
              } else if (id == (0x02035c40u | 5)) {
                if (s.reset) {
                  wpi::hal::HandleBase::ResetGlobalHandles();
                } else {
                  HAL_FreeA301(s.target);
                }
                s.closed.release();
              }
            },
            &state),
        HALSIM_CancelCanSendMessageCallback};

    int32_t writeStatus = 0;
    std::thread writer{[&] {
      HAL_SetA301Setpoint(target.handle, 0.75, HAL_A301_CONTROL_TYPE_DUTY_CYCLE,
                          0.0, &writeStatus);
    }};
    bool sending = state.sending.try_acquire_for(2s);
    HAL_SetA301Inverted(source.handle, true, &status);
    writer.join();
    CHECK(sending);
    CHECK(state.closedDuringSend);
    CHECK(status == (state.reset ? HAL_HANDLE_ERROR : 0));
    CHECK(writeStatus == HAL_HANDLE_ERROR);
    CHECK(state.stops == 1);
  }
  A301Handle reopened{HAL_InitializeA301(0, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(HAL_GetA301Throttle(reopened.handle, &status) == 0.0);
  CHECK(status == 0);
}

TEST_CASE("A301 reset wakes setpoint writers before stopping other motors",
          "[hal][a301]") {
  using namespace std::chrono_literals;
  int32_t status = 0;
  A301Handle first{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  A301Handle second{HAL_InitializeA301(1, 6, "A301Test", &status)};
  REQUIRE(status == 0);
  // Exercise both reset orders. The active send defers its own stop.
  int bus = GENERATE(0, 1);
  CAPTURE(bus);
  auto motor = bus == 0 ? first.handle : second.handle;
  struct State {
    int bus;
    std::binary_semaphore start{0};
    std::binary_semaphore writing{0};
    std::binary_semaphore done{0};
    bool stopped = false;
  } state{bus};
  CallbackHandle callback{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t bus, uint32_t,
             const HAL_CANMessage*, int32_t period, int32_t*) {
            auto& s = *static_cast<State*>(param);
            if (bus != s.bus) {
              s.stopped = s.done.try_acquire_for(1s);
            } else if (period > 0) {
              s.start.release();
              if (s.writing.try_acquire_for(2s) &&
                  !s.done.try_acquire_for(10ms)) {
                wpi::hal::HandleBase::ResetGlobalHandles();
              }
            }
          },
          &state),
      HALSIM_CancelCanSendMessageCallback};
  int32_t waitingStatus = 0;
  std::thread writer{[&] {
    if (state.start.try_acquire_for(2s)) {
      state.writing.release();
      HAL_SetA301Setpoint(motor, 0.25, HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0,
                          &waitingStatus);
      state.done.release();
    }
  }};
  HAL_SetA301Setpoint(motor, 0.5, HAL_A301_CONTROL_TYPE_DUTY_CYCLE, 0.0,
                      &status);
  writer.join();
  CHECK(state.stopped);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(waitingStatus == HAL_HANDLE_ERROR);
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
  enum class Trigger { kFree, kReset, kNestedSend, kStartup };
  auto trigger = GENERATE(Trigger::kFree, Trigger::kReset, Trigger::kNestedSend,
                          Trigger::kStartup);
  CAPTURE(trigger);
  int32_t status = 0;
  A301Handle motor{HAL_INVALID_HANDLE};
  if (trigger != Trigger::kStartup) {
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
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage*, int32_t periodMs, int32_t*) {
            auto& state = *static_cast<State*>(param);
            if (state.closed) {
              return;
            }
            if (state.trigger == Trigger::kNestedSend && periodMs > 0) {
              int32_t status = 0;
              HAL_SetA301Inverted(state.handle, true, &status);
              return;
            }
            if (periodMs <= 0 && id != (0x02035c40u | 5)) {
              return;
            }
            state.closed = true;
            if (state.trigger == Trigger::kReset ||
                state.trigger == Trigger::kStartup) {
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
  if (trigger == Trigger::kStartup) {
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
  uint32_t id = (trigger == Trigger::kStartup ? 0x02030080u : 0x02030000u) | 5;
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

TEST_CASE("A301 periodic status cache preserves the newest valid sample",
          "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Sample {
    int64_t timestamp;
    float velocity;
    int32_t result = 0;
    uint8_t size = 8;
  } sample{wpi::util::Now(), 80.0f};
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t* status) {
            if (id != (0x0203b880u | 5)) {
              return;
            }
            auto& sample = *static_cast<Sample*>(param);
            *status = sample.result;
            if (*status == 0) {
              message->timeStamp = sample.timestamp;
              message->message.dataSize = sample.size;
              StoreFloatLE(message->message.data, sample.velocity);
            }
          },
          &sample),
      HALSIM_CancelCanReceiveMessageCallback};

  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  REQUIRE(status == 0);
  REQUIRE(frame.encoderVelocity == 80.0);
  auto timestamp = frame.timestamp;
  double expectedVelocity = frame.encoderVelocity;

  SECTION("an older read finishes after the newer one") {
    sample = {timestamp - 1, 40.0f};
    HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
    CHECK(status == 0);
  }
  SECTION("new data arrives in the same paused clock tick") {
    sample.velocity = 100.0f;
    expectedVelocity = 100.0;
    HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
    CHECK(status == 0);
    CHECK(frame.encoderVelocity == 100.0);
  }
  SECTION("a receive error is distinct from a missing frame") {
    sample.result = HAL_ERR_CANSessionMux_NotInitialized;
    HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
    CHECK(status == HAL_ERR_CANSessionMux_NotInitialized);
  }
  SECTION("a short frame cannot replace a valid sample") {
    sample.size = 4;
    HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
    CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  }

  sample.result = HAL_ERR_CANSessionMux_MessageNotFound;
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == 0);
  CHECK(frame.timestamp == timestamp);
  CHECK(frame.encoderVelocity == expectedVelocity);
}

TEST_CASE(
    "A301 overlapping status reads keep the last delivery in a paused tick",
    "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct Samples {
    HAL_A301Handle handle;
    int reads = 0;
    HAL_A301PeriodicStatus2 newer{};
    int32_t nestedStatus = 0;
  } samples{motor.handle};
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& samples = *static_cast<Samples*>(param);
            if (id != (0x0203b880u | 5) || ++samples.reads > 2) {
              return;
            }
            message->timeStamp = wpi::util::Now();
            message->message.dataSize = 8;
            StoreFloatLE(message->message.data,
                         samples.reads == 1 ? 10.0f : 20.0f);
            *status = 0;
            if (samples.reads == 1) {
              // Finish the second read before the first can update the cache.
              HAL_GetA301PeriodicStatus2(samples.handle, &samples.newer,
                                         &samples.nestedStatus);
            }
          },
          &samples),
      HALSIM_CancelCanReceiveMessageCallback};

  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  REQUIRE(status == 0);
  REQUIRE(samples.nestedStatus == 0);
  CHECK(samples.newer.encoderVelocity == 20.0);
  CHECK(frame.encoderVelocity == 20.0);
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  REQUIRE(status == 0);
  CHECK(frame.timestamp == samples.newer.timestamp);
  CHECK(frame.encoderVelocity == 20.0);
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

  // A second read without a new frame returns this controller's cached sample.
  receiveData.status3 = nullptr;
  HAL_A301PeriodicStatus3 cached{};
  HAL_GetA301PeriodicStatus3(a301.handle, &cached, &status);
  REQUIRE(status == 0);
  CHECK(cached.timestamp == frame3.timestamp);
  CHECK(cached.absoluteEncoderPosition == frame3.absoluteEncoderPosition);
}

TEST_CASE("A301 configuration request and response frames", "[hal][a301]") {
  HAL_Initialize();
  bool pauseTiming = GENERATE(false, true);
  CAPTURE(pauseTiming);
  auto timing = PauseTimingIf(pauseTiming);

  std::vector<SentFrame> sentFrames;
  struct Response {
    PendingReply pending;
    uint8_t inverted = 0xfe;
  } response;
  auto sendCallback = RecordSentFrames(sentFrames);
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t messageId,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& response = *static_cast<Response*>(param);
            if (!response.pending.Take(messageId)) {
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
                StoreU32LE(data.data(), HAL_A301_IDLE_MODE_BRAKE);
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
                StoreFloatLE(data.data(), 0.125f);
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

  // Consume the old reply first. With timing paused the new firmware reply
  // has the same timestamp and payload as the old one.
  response.pending.id = 0x02033800u | 5;
  HAL_A301FirmwareVersion version{};
  HAL_GetA301FirmwareVersion(a301.handle, &version, &status);
  REQUIRE(status == 0);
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
  CHECK_FALSE(HAL_GetA301Inverted(a301.handle, &status));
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
}

TEST_CASE("A301 rejects cached replies while simulation time is paused",
          "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);

  DelayedReply reply;
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t* status) {
            message->timeStamp = wpi::util::Now();
            if (id == (0x02033800u | 5)) {
              // The firmware request never produces a new reply.
              message->message.dataSize = 8;
              message->message.data[0] = 27;
            } else if (id == (0x02034880u | 5)) {
              // Replay an old success until the controller rejects the write.
              bool rejected = static_cast<DelayedReply*>(param)->Ready(id);
              message->message.dataSize = 5;
              message->message.data[0] = rejected;
              StoreU32LE(message->message.data + 1, 1000);
            } else if (id == (0x0203b880u | 5)) {
              message->message.dataSize = 8;
              message->timeStamp -= 600'000'000;
            } else {
              return;
            }
            *status = 0;
          },
          &reply),
      HALSIM_CancelCanReceiveMessageCallback};

  SECTION("firmware read") {
    HAL_A301FirmwareVersion version{};
    HAL_GetA301FirmwareVersion(motor.handle, &version, &status);
    CHECK(status == HAL_CAN_TIMEOUT);
    CHECK(version.raw == 0);
  }
  SECTION("rejected period change") {
    HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 250, &status);
    REQUIRE(status == HAL_USE_LAST_ERROR);
    HAL_GetLastError(&status);
    CHECK(status == HAL_INCOMPATIBLE_STATE);
    // A cached acknowledgement must not extend the default 500 ms timeout.
    status = 0;
    HAL_A301PeriodicStatus2 frame{};
    HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
    CHECK(status == HAL_CAN_TIMEOUT);
  }
}

TEST_CASE("A301 ignores acknowledgements received while waiting to send",
          "[hal][a301]") {
  HAL_Initialize();
  auto timing = PauseTimingIf(true);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  struct State {
    std::binary_semaphore sending{0};
    std::binary_semaphore drained{0};
    int64_t oldTimestamp = wpi::util::Now();
    int reads = 0;
  } state;
  CallbackHandle send{
      HALSIM_RegisterCanSendMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             const HAL_CANMessage* message, int32_t, int32_t*) {
            if (id == (0x02034c80u | 5) && message->dataSize == 0) {
              // Reserve the request ID until the other thread drains its reply.
              auto& state = *static_cast<State*>(param);
              state.sending.release();
              if (state.drained.try_acquire_for(std::chrono::seconds{2})) {
                HALSIM_StepTimingAsync(10'000'000);
              }
            }
          },
          &state),
      HALSIM_CancelCanSendMessageCallback};
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& state = *static_cast<State*>(param);
            if (id == (0x02034880u | 5)) {
              if (++state.reads == 1) {
                state.drained.release();
                return;
              }
              // The old success precedes the new rejection by 10 ms.
              bool stale = state.reads == 2;
              message->timeStamp =
                  stale ? state.oldTimestamp : wpi::util::Now();
              message->message.dataSize = 5;
              message->message.data[0] = !stale;
              StoreU32LE(message->message.data + 1, 1000);
            } else if (id == (0x0203b880u | 5)) {
              message->timeStamp = wpi::util::Now() - 700'000'000;
              message->message.dataSize = 8;
            } else {
              return;
            }
            *status = 0;
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t periodStatus = 0;
  std::thread writer{[&] {
    if (state.sending.try_acquire_for(std::chrono::seconds{2})) {
      HAL_SetA301StatusFramePeriod(motor.handle, HAL_A301_STATUS_2, 20,
                                   &periodStatus);
      HAL_GetLastError(&periodStatus);
    }
  }};
  HAL_CANMessage blocker{};
  HAL_CAN_SendMessage(0, 0x02034c80u | 5, &blocker, 0, &status);
  writer.join();
  CHECK(status == 0);
  CHECK(periodStatus == HAL_INCOMPATIBLE_STATE);
  CHECK(state.reads == 3);
  HAL_A301PeriodicStatus2 frame{};
  HAL_GetA301PeriodicStatus2(motor.handle, &frame, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
}

TEST_CASE("A301 propagates receive failures before and after a request",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  enum class Failure { kFirstRead, kSecondRead, kAfterSend };
  struct State {
    Failure failure;
    int reads = 0;
  } state{
      GENERATE(Failure::kFirstRead, Failure::kSecondRead, Failure::kAfterSend)};
  CAPTURE(state.failure);
  std::vector<SentFrame> frames;
  auto send = RecordSentFrames(frames);
  CallbackHandle receive{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto& state = *static_cast<State*>(param);
            if (++state.reads == 1 && state.failure == Failure::kSecondRead) {
              message->message.dataSize = 1;
              *status = 0;
            } else if (state.reads == 1 &&
                       state.failure == Failure::kAfterSend) {
              *status = HAL_ERR_CANSessionMux_MessageNotFound;
            } else {
              *status = HAL_ERR_CANSessionMux_NotInitialized;
            }
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback};
  HAL_GetA301Inverted(motor.handle, &status);
  CHECK(status == HAL_ERR_CANSessionMux_NotInitialized);
  CHECK(state.reads == (state.failure == Failure::kFirstRead ? 1 : 2));
  CHECK(frames.size() == (state.failure == Failure::kAfterSend ? 1 : 0));
}

TEST_CASE("A301 waits for a fresh configuration reply", "[hal][a301]") {
  HAL_Initialize();
  bool pauseTiming = GENERATE(false, true);
  CAPTURE(pauseTiming);
  auto timing = PauseTimingIf(pauseTiming);
  DelayedReply reply;
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t messageId,
             HAL_CANReceiveMessage* message, int32_t* status) {
            if (messageId != (0x02035040u | 5)) {
              return;
            }
            auto& reply = *static_cast<DelayedReply*>(param);
            bool fresh = reply.Ready(messageId);
            // With time running only the timestamp changes. With time paused
            // a valid reply replaces a malformed cached packet.
            bool paused = HALSIM_IsTimingPaused();
            message->timeStamp = fresh ? wpi::util::Now() : reply.cachedTime;
            message->message.dataSize = !fresh && paused ? 2 : 1;
            message->message.data[0] = 1;
            *status = 0;
          },
          &reply),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t status = 0;
  A301Handle a301{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(HAL_GetA301Inverted(a301.handle, &status));
  CHECK(status == 0);
  CHECK(reply.polls == 2);
}

TEST_CASE("A301 send callbacks never wait for a busy configuration transaction",
          "[hal][a301]") {
  HAL_Initialize();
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

TEST_CASE("A301 rejects nested configuration transactions", "[hal][a301]") {
  HAL_Initialize();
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

TEST_CASE("A301 free and reset stop the setpoint during a configuration read",
          "[hal][a301]") {
  HAL_Initialize();
  bool reset = GENERATE(false, true);
  CAPTURE(reset);
  int32_t status = 0;
  A301Handle motor{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  HAL_SetA301Setpoint(motor.handle, 125.0, HAL_A301_CONTROL_TYPE_VELOCITY, 0.0,
                      &status);
  REQUIRE(status == 0);

  struct ReadState {
    std::binary_semaphore polling{0};
    std::binary_semaphore freed{0};
    int reads = 0;
    std::vector<SentFrame> frames;
    bool stopped = false;
  } state;
  auto sendCallback = RecordSentFrames(state.frames);
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage*, int32_t*) {
            auto& state = *static_cast<ReadState*>(param);
            // Skip the pre-request read and hold the first response poll open.
            if (id != (0x02035040u | 5) || ++state.reads != 2) {
              return;
            }
            state.polling.release();
            if (state.freed.try_acquire_for(std::chrono::seconds{2})) {
              state.stopped = std::any_of(
                  state.frames.begin(), state.frames.end(), [](const auto& f) {
                    return f.messageId == (0x02030000u | 5) &&
                           f.periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING;
                  });
            }
          },
          &state),
      HALSIM_CancelCanReceiveMessageCallback};

  std::thread reader{[&] { HAL_GetA301Inverted(motor.handle, &status); }};
  bool polling = state.polling.try_acquire_for(std::chrono::seconds{2});
  if (reset) {
    wpi::hal::HandleBase::ResetGlobalHandles();
  } else {
    HAL_FreeA301(motor.handle);
  }
  state.freed.release();
  reader.join();
  motor.handle = HAL_INVALID_HANDLE;
  CHECK(polling);
  CHECK(state.stopped);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(state.reads == 2);
}

TEST_CASE("A301 reset during startup cancels the initial setpoint",
          "[hal][a301]") {
  HAL_Initialize();
  std::vector<SentFrame> frames;
  auto sendCallback = RecordSentFrames(frames);
  struct Startup {
    bool resetOnSend;
    int requests = 0;
    int reads = 0;
  } startup{GENERATE(false, true)};
  CAPTURE(startup.resetOnSend);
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
  A301Handle interrupted{HAL_InitializeA301(0, 5, "A301Test", &status)};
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
  A301Handle reopened{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  CHECK(reopened.handle != HAL_INVALID_HANDLE);
}

TEST_CASE("A301 can reopen before an old configuration read returns",
          "[hal][a301]") {
  HAL_Initialize();
  int32_t status = 0;
  struct ReadState {
    A301Handle first{HAL_INVALID_HANDLE};
    A301Handle replacement{HAL_INVALID_HANDLE};
    int reads = 0;
    int32_t reopenStatus = 0;
    std::vector<SentFrame> frames;
  } state;
  state.first.handle = HAL_InitializeA301(0, 5, "A301Test", &status);
  REQUIRE(status == 0);
  auto sendCallback = RecordSentFrames(state.frames);
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t id,
             HAL_CANReceiveMessage*, int32_t*) {
            auto& state = *static_cast<ReadState*>(param);
            if (id != (0x02035040u | 5) || ++state.reads != 2) {
              return;
            }
            HAL_FreeA301(state.first.handle);
            state.first.handle = HAL_INVALID_HANDLE;
            state.replacement.handle =
                HAL_InitializeA301(0, 5, "A301Test", &state.reopenStatus);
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

TEST_CASE("A301 status frame periods", "[hal][a301]") {
  HAL_Initialize();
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
  } response;
  auto sendCallback = RecordSentFrames(sentFrames);
  CallbackHandle receiveCallback{
      HALSIM_RegisterCanReceiveMessageCallback(
          [](const char*, void* param, int32_t, uint32_t messageId,
             HAL_CANReceiveMessage* message, int32_t* status) {
            auto response = static_cast<Response*>(param);
            response->messageId = messageId;
            message->timeStamp = wpi::util::Now();
            if (messageId == (0x0203b880u | 5)) {
              message->timeStamp -= 600'000'000;
              message->message.dataSize = 8;
            } else if (!response->pending.Take(messageId)) {
              return;
            } else if ((messageId & ~0xffu) == 0x02034800) {
              message->message.dataSize = response->setSize;
              message->message.data[0] = response->result;
              StoreU32LE(message->message.data + 1, response->period);
            } else if ((messageId & ~0xffu) == 0x02034000) {
              message->message.dataSize = 4;
              StoreU32LE(message->message.data, response->period);
            } else {
              return;
            }
            *status = 0;
          },
          &response),
      HALSIM_CancelCanReceiveMessageCallback};

  int32_t status = 0;
  A301Handle a301{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  for (uint32_t i = 0; i < 4; ++i) {
    auto frame = static_cast<HAL_A301PeriodicFrame>(i);
    sentFrames.clear();
    HAL_SetA301StatusFramePeriod(a301.handle, frame, 256, &status);
    REQUIRE(status == 0);
    REQUIRE(sentFrames.size() == 1);
    CHECK(sentFrames[0].messageId == ((0x02034c00u + i * 0x40) | 5));
    CHECK(sentFrames[0].message.dataSize == 4);
    CHECK(sentFrames[0].message.data[0] == 0);
    CHECK(sentFrames[0].message.data[1] == 1);
    CHECK(sentFrames[0].message.data[2] == 0);
    CHECK(sentFrames[0].message.data[3] == 0);
    CHECK(response.messageId == ((0x02034800u + i * 0x40) | 5));
  }

  // The controller accepted 1000 ms instead of the requested 256 ms.
  HAL_A301PeriodicStatus2 frame2{};
  HAL_GetA301PeriodicStatus2(a301.handle, &frame2, &status);
  REQUIRE(status == 0);

  response.period = 125;
  response.result = 1;
  HAL_SetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, 125, &status);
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

  response.setSize = 5;
  for (uint32_t period : {1001u, 0x7fffffffu, 0xffffffffu}) {
    CAPTURE(period);
    response.period = period;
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
  response.period = 0;
  CHECK(HAL_GetA301StatusFramePeriod(a301.handle, HAL_A301_STATUS_2, &status) ==
        0);
  CHECK(status == 0);
}

TEST_CASE("A301 status period cache follows the controller", "[hal][a301]") {
  HAL_Initialize();
  struct Controller {
    PendingReply pending;
    uint32_t period = 20;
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
  A301Handle first{HAL_InitializeA301(0, 5, "A301Test", &status)};
  REQUIRE(status == 0);
  HAL_A301PeriodicStatus2 frame{};
  SECTION("reopening a controller with a retained period") {
    HAL_GetA301PeriodicStatus2(first.handle, &frame, &status);
    CHECK(status == HAL_CAN_TIMEOUT);
    HAL_SetA301StatusFramePeriod(first.handle, HAL_A301_STATUS_2, 1000,
                                 &status);
    REQUIRE(status == 0);
    HAL_FreeA301(first.handle);
    first.handle = HAL_INVALID_HANDLE;
    A301Handle reopened{HAL_InitializeA301(0, 5, "A301Test", &status)};
    REQUIRE(status == 0);
    HAL_GetA301PeriodicStatus2(reopened.handle, &frame, &status);
    CHECK(status == 0);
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
                messages[0].messageId = 0x0203b843u;
                break;
              default:
                messages[0].messageId = 0x0203b800u | 17;
                break;
            }
            *messagesRead = 1;
            *status = HAL_ERR_CANSessionMux_SessionOverrun;
          },
          &detection),
      HALSIM_CancelCanReadStreamCallback};

  int32_t status = 0;
  CHECK(HAL_DetectA301DeviceId(5, &status) == 17);
  REQUIRE(status == 0);
  CHECK(detection.busId == 5);
  CHECK(detection.messageId == 0x0203b800);
  CHECK(detection.messageIdMask == 0xffffffc0u);
  CHECK(detection.samples == 4);

  // A reopened controller may retain the maximum status 0 period.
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
  constexpr uint32_t duty = 0x02030080u | 6;
  constexpr uint32_t velocity = 0x02030000u | 6;
  HAL_CANMessage message{};
  message.dataSize = 8;
  HAL_CAN_SendMessage(0, duty, &message, 10, &status);
  REQUIRE(status == 0);
  std::vector<SentFrame> frames;
  auto callback = RecordSentFrames(frames);
  HAL_SetA301Setpoint(motor.handle, 125.0, HAL_A301_CONTROL_TYPE_VELOCITY, 0.0,
                      &status);
  REQUIRE(status == 0);
  HAL_FreeA301(motor.handle);
  REQUIRE(frames.size() == 2);
  CHECK(frames[0].messageId == velocity);
  CHECK(frames[0].periodMs == 20);
  CHECK(frames[1].messageId == velocity);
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
