// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <optional>
#include <semaphore>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "CANAPIInternal.hpp"
#include "wpi/hal/CANAPI.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/HandlesInternal.hpp"
#include "wpi/hal/simulation/CanData.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/util/detail/WaitSignal.hpp"
#include "wpi/util/scope"
#include "wpi/util/timestamp.hpp"

namespace wpi::hal {
static constexpr int32_t CAN_BUS_S0 = 0;

struct CANTestStore {
  CANTestStore(int32_t busId, int32_t deviceId, int32_t* status,
               std::function<void()> onClosed = {})
      : deviceId{deviceId} {
    handle = onClosed ? can::InitializeCAN(busId, HAL_CAN_MAN_TEAM_USE,
                                           deviceId, HAL_CAN_DEV_MISCELLANEOUS,
                                           status, std::move(onClosed))
                      : HAL_InitializeCAN(busId, HAL_CAN_MAN_TEAM_USE, deviceId,
                                          HAL_CAN_DEV_MISCELLANEOUS, status);
  }

  ~CANTestStore() {
    if (handle != HAL_INVALID_HANDLE) {
      HAL_CleanCAN(handle);
    }
  }

  int32_t deviceId;
  HAL_CANHandle handle;
};

struct CANReceiveCallbackStore {
  explicit CANReceiveCallbackStore(int32_t handle) { this->handle = handle; }
  ~CANReceiveCallbackStore() { HALSIM_CancelCanReceiveMessageCallback(handle); }
  int32_t handle;
};

struct CANSendCallbackStore {
  explicit CANSendCallbackStore(int32_t handle) { this->handle = handle; }
  ~CANSendCallbackStore() { HALSIM_CancelCanSendMessageCallback(handle); }
  int32_t handle;
};

TEST_CASE("CAN simulation enforces Systemcore and Motioncore bus limits",
          "[hal][can]") {
  int32_t status = 0;
  for (int bus : {-1, 25}) {
    CAPTURE(bus);
    CANTestStore invalid{bus, 3, &status};
    CHECK(invalid.handle == HAL_INVALID_HANDLE);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  }
  for (int bus : {4, 5, 24}) {
    CAPTURE(bus);
    CANTestStore device{bus, 3, &status};
    REQUIRE(status == 0);
    HAL_CANMessage message{};
    HAL_WriteCANPacket(device.handle, 42, &message, &status);
    CHECK(status == 0);
    message.flags = HAL_CAN_FD_DATALENGTH;
    HAL_WriteCANPacket(device.handle, 42, &message, &status);
    CHECK(status == (bus < 5 ? 0 : HAL_PARAMETER_OUT_OF_RANGE));
  }
}

TEST_CASE("CAN repeats on different buses survive transmit warnings",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore first{0, 3, &status};
  CANTestStore second{5, 3, &status};
  REQUIRE(status == 0);
  std::vector<int> stoppedBuses;
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t bus, uint32_t, const HAL_CANMessage*,
         int32_t periodMs, int32_t* status) {
        if (periodMs > 0) {
          *status = bus == 0 ? HAL_WARN_CANSessionMux_TxQueueFull
                             : HAL_WARN_CANSessionMux_SocketBufferFull;
        } else if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
          static_cast<std::vector<int>*>(param)->push_back(bus);
        }
      },
      &stoppedBuses)};
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(first.handle, 42, &message, 20, &status);
  CHECK(status == HAL_WARN_CANSessionMux_TxQueueFull);
  HAL_WriteCANPacketRepeating(second.handle, 42, &message, 20, &status);
  CHECK(status == HAL_WARN_CANSessionMux_SocketBufferFull);
  HAL_CleanCAN(first.handle);
  CHECK(stoppedBuses == std::vector<int>{0});
  HAL_CleanCAN(second.handle);
  CHECK(stoppedBuses == std::vector<int>{0, 5});
}

TEST_CASE("An oversized CAN packet cannot replace a valid cached packet",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  HAL_CANReceiveMessage sample{};
  {
    HAL_CANReceiveMessage incoming{};
    CANReceiveCallbackStore callback{HALSIM_RegisterCanReceiveMessageCallback(
        [](const char*, void* param, int32_t, uint32_t,
           HAL_CANReceiveMessage* message, int32_t*) {
          *message = *static_cast<HAL_CANReceiveMessage*>(param);
        },
        &incoming)};
    incoming.message.dataSize = 1;
    incoming.message.data[0] = 17;
    HAL_ReadCANPacketNew(device.handle, 42, &sample, &status);
    REQUIRE(status == 0);
    ++incoming.timeStamp;
    incoming.message.dataSize = sizeof(incoming.message.data) + 1;
    incoming.message.data[0] = 23;
    HAL_ReadCANPacketLatest(device.handle, 42, &sample, &status);
    CHECK(status == HAL_ERR_CANSessionMux_InvalidBuffer);
  }
  HAL_ReadCANPacketLatest(device.handle, 42, &sample, &status);
  REQUIRE(status == 0);
  CHECK(sample.message.dataSize == 1);
  CHECK(sample.message.data[0] == 17);
}

TEST_CASE("CANTest CanIdPacking", "[hal][can]") {
  int32_t status = 0;
  int32_t deviceId = 12;
  CANTestStore testStore(CAN_BUS_S0, deviceId, &status);
  REQUIRE(0 == status);

  std::pair<int32_t, bool> storePair;
  storePair.second = false;

  auto cbHandle = HALSIM_RegisterCanSendMessageCallback(
      [](const char* name, void* param, int32_t busId, uint32_t messageId,
         const struct HAL_CANMessage* message, int32_t periodMs,
         int32_t* status) {
        std::pair<int32_t, bool>* paramI =
            reinterpret_cast<std::pair<int32_t, bool>*>(param);
        paramI->first = messageId;
        paramI->second = true;
      },
      &storePair);

  CANSendCallbackStore cbStore(cbHandle);
  HAL_CANMessage message;
  std::memset(&message, 0, sizeof(message));
  message.dataSize = 8;

  int32_t apiId = 42;

  HAL_WriteCANPacket(testStore.handle, apiId, &message, &status);

  REQUIRE(0 == status);

  REQUIRE(storePair.second);

  REQUIRE(0 != storePair.first);

  REQUIRE(deviceId == (storePair.first & 0x3F));
  REQUIRE(apiId == ((storePair.first & 0x0000FFC0) >> 6));
  REQUIRE(static_cast<int32_t>(HAL_CANManufacturer::HAL_CAN_MAN_TEAM_USE) ==
          (storePair.first & 0x00FF0000) >> 16);
  REQUIRE(static_cast<int32_t>(HAL_CANDeviceType::HAL_CAN_DEV_MISCELLANEOUS) ==
          (storePair.first & 0x1F000000) >> 24);
}

TEST_CASE("CAN handles cannot alias later allocations", "[hal][can]") {
  int32_t status = 0;
  CANTestStore first{0, 3, &status};
  REQUIRE(status == 0);
  auto stale = first.handle;
  HAL_CleanCAN(stale);
  // Reuse past the range of the eight-bit reset counter.
  for (int i = 0; i < 256; ++i) {
    CANTestStore temporary{0, 7, &status};
    REQUIRE(temporary.handle != HAL_INVALID_HANDLE);
  }
  CANTestStore replacement{0, 7, &status};
  REQUIRE(status == 0);
  CHECK(stale != replacement.handle);
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(stale, 42, &message, 20, &status);
  CHECK(status == HAL_HANDLE_ERROR);
  HAL_CleanCAN(stale);
  status = 0;
  HAL_WriteCANPacket(replacement.handle, 42, &message, &status);
  CHECK(status == 0);
}

TEST_CASE("CAN cleanup cancels only owned repeating frames", "[hal][can]") {
  bool reset = GENERATE(false, true);
  CAPTURE(reset);
  int32_t status = 0;
  CANTestStore first{0, 3, &status};
  CANTestStore second{0, 3, &status};
  REQUIRE(status == 0);
  std::vector<int> stops;
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t id, const HAL_CANMessage*,
         int32_t periodMs, int32_t*) {
        if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
          static_cast<std::vector<int>*>(param)->push_back((id >> 6) & 0x3ff);
        }
      },
      &stops)};
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(first.handle, 1, &message, 20, &status);
  HAL_WriteCANPacketRepeating(first.handle, 2, &message, 20, &status);
  HAL_StopCANPacketRepeating(first.handle, 2, &status);
  HAL_WriteCANPacket(first.handle, 3, &message, &status);
  HAL_WriteCANPacketRepeating(first.handle, 4, &message, 20, &status);
  HAL_WriteCANPacketRepeating(second.handle, 4, &message, 10, &status);
  HAL_WriteCANRTRFrame(first.handle, 1, &message, &status);
  REQUIRE(status == 0);
  // Rejected writes must leave the existing timer with its original owner.
  HAL_WriteCANPacketRepeating(second.handle, 1, &message, -2, &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  stops.clear();
  if (reset) {
    HandleBase::ResetGlobalHandles();
    HAL_WriteCANPacket(first.handle, 1, &message, &status);
    CHECK(status == HAL_HANDLE_ERROR);
  } else {
    HAL_CleanCAN(first.handle);
    CHECK(stops == std::vector<int>{1});
    HAL_CleanCAN(second.handle);
  }
  std::sort(stops.begin(), stops.end());
  CHECK(stops == std::vector<int>{1, 4});
}

TEST_CASE("CAN stop callbacks can replace a later frame during cleanup",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  HAL_CANMessage message{};
  for (int api : {10, 11}) {
    HAL_WriteCANPacketRepeating(device.handle, api, &message, 20, &status);
    REQUIRE(status == 0);
  }
  struct State {
    int stops = 0;
    int32_t status = HAL_HANDLE_ERROR;
  } state;
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t bus, uint32_t id,
         const HAL_CANMessage* msg, int32_t period, int32_t*) {
        auto& s = *static_cast<State*>(param);
        if (period == HAL_CAN_SEND_PERIOD_STOP_REPEATING && ++s.stops == 1) {
          // Toggle the low API bit to replace whichever ID is still live.
          HAL_CAN_SendMessage(bus, id ^ (1u << 6), msg, 15, &s.status);
        }
      },
      &state)};
  HAL_CleanCAN(device.handle);
  CHECK(state.stops == 1);
  CHECK(state.status == 0);
}

TEST_CASE("CAN cleanup retains a timer until its stop is accepted",
          "[hal][can]") {
  int32_t status = 0;
  struct State {
    bool transient;
    uint32_t id = 0;
    int stops = 0;
    int otherStops = 0;
    bool active = false;
    bool reject = true;
    int completions = 0;
  } state{GENERATE(false, true)};
  CAPTURE(state.transient);
  CANTestStore device{0, 3, &status, [&] {
                        CHECK_FALSE(state.active);
                        CHECK(state.otherStops == 1);
                        ++state.completions;
                      }};
  REQUIRE(status == 0);
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t id, const HAL_CANMessage*,
         int32_t period, int32_t* status) {
        auto& s = *static_cast<State*>(param);
        if (((id >> 6) & 0x3ff) == 43) {
          if (period == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
            ++s.otherStops;
          }
          return;
        }
        if (period == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
          ++s.stops;
          if (s.reject) {
            s.reject = !s.transient;
            *status = HAL_CAN_BUFFER_OVERRUN;
            return;
          }
        }
        s.id = id;
        s.active = period > 0;
      },
      &state)};
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(device.handle, 42, &message, 20, &status);
  REQUIRE(status == 0);
  HAL_WriteCANPacketRepeating(device.handle, 43, &message, 20, &status);
  REQUIRE(status == 0);
  HAL_CleanCAN(device.handle);
  CHECK(state.otherStops == 1);
  CHECK(state.stops == 2);
  if (!state.transient) {
    CHECK(state.active);
    CHECK(state.completions == 0);
    state.reject = false;
    SECTION("Reset retries the stop after the handle has been removed") {
      HandleBase::ResetGlobalHandles();
      CHECK(state.stops == 3);
    }
    SECTION("A raw one-shot supersedes the timer") {
      HAL_CAN_SendMessage(0, state.id, &message, HAL_CAN_SEND_PERIOD_NO_REPEAT,
                          &status);
      CHECK(status == 0);
      CHECK(state.stops == 2);
    }
  }
  CHECK_FALSE(state.active);
  CHECK(state.completions == 1);
  HandleBase::ResetGlobalHandles();
  CHECK(state.completions == 1);
}

TEST_CASE("CAN rejected writes preserve the previous timer owner",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore first{0, 3, &status};
  CANTestStore second{0, 3, &status};
  REQUIRE(status == 0);
  int period = GENERATE(HAL_CAN_SEND_PERIOD_STOP_REPEATING,
                        HAL_CAN_SEND_PERIOD_NO_REPEAT, 10);
  struct State {
    HAL_CANHandle owner;
    bool closeDuringWrite;
    uint32_t id = 0;
    bool reject = false;
    int stops = 0;
  } state{first.handle, GENERATE(false, true)};
  bool raw = GENERATE(false, true);
  CAPTURE(period, state.closeDuringWrite, raw);
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t id, const HAL_CANMessage*,
         int32_t periodMs, int32_t* status) {
        auto& state = *static_cast<State*>(param);
        state.id = id;
        if (std::exchange(state.reject, false)) {
          if (state.closeDuringWrite) {
            HAL_CleanCAN(state.owner);
          }
          *status = HAL_ERR_CANSessionMux_NotInitialized;
        } else if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
          ++state.stops;
        }
      },
      &state)};

  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(first.handle, 42, &message, 20, &status);
  REQUIRE(status == 0);
  state.reject = true;
  if (raw) {
    HAL_CAN_SendMessage(0, state.id, &message, period, &status);
  } else if (period == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
    HAL_StopCANPacketRepeating(first.handle, 42, &status);
  } else if (period == HAL_CAN_SEND_PERIOD_NO_REPEAT) {
    HAL_WriteCANPacket(second.handle, 42, &message, &status);
  } else {
    HAL_WriteCANPacketRepeating(second.handle, 42, &message, period, &status);
  }
  CHECK(status == (!raw && state.closeDuringWrite && period < 0
                       ? HAL_HANDLE_ERROR
                       : HAL_ERR_CANSessionMux_NotInitialized));
  CHECK(state.stops == (state.closeDuringWrite ? 1 : 0));
  HAL_CleanCAN(second.handle);
  CHECK(state.stops == (state.closeDuringWrite ? 1 : 0));
  HAL_CleanCAN(first.handle);
  CHECK(state.stops == 1);
}

struct CANSendLog {
  std::vector<std::pair<uint32_t, int>> writes;
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t id, const HAL_CANMessage*,
         int32_t periodMs, int32_t*) {
        static_cast<CANSendLog*>(param)->writes.emplace_back(id, periodMs);
      },
      this)};
};

TEST_CASE("CAN replacement switches only its own repeating packet",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  CANSendLog log;
  HAL_CANMessage message{};
  auto replace = [&](int api, int period) {
    return can::ReplaceRepeatingPacket(device.handle, api, &message, period,
                                       &status);
  };
  HAL_WriteCANPacketRepeating(device.handle, 10, &message, 50, &status);
  REQUIRE(status == 0);
  REQUIRE(replace(11, 20));
  REQUIRE(log.writes.size() == 2);
  auto first = log.writes.back().first;
  log.writes.clear();

  CHECK_FALSE(replace(12, 0));
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  message.dataSize = 9;
  CHECK_FALSE(replace(12, 20));
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  message.dataSize = 0;
  REQUIRE(replace(11, 30));
  CHECK(log.writes == std::vector{std::pair{first, 30}});

  bool raw = GENERATE(false, true);
  CAPTURE(raw);
  if (raw) {
    HAL_CAN_SendMessage(0, first, &message, 15, &status);
    REQUIRE(status == 0);
  }
  log.writes.clear();
  REQUIRE(replace(12, 40));
  REQUIRE(log.writes.size() == (raw ? 1 : 2));
  if (!raw) {
    CHECK(log.writes.front() ==
          std::pair{first, HAL_CAN_SEND_PERIOD_STOP_REPEATING});
  }
  CHECK(log.writes.back().second == 40);
  auto second = log.writes.back().first;
  CHECK(((second >> 6) & 0x3ff) == 12);
  log.writes.clear();
  HAL_CleanCAN(device.handle);
  REQUIRE(log.writes.size() == 2);
  CHECK(std::count(log.writes.begin(), log.writes.end(),
                   std::pair{second, HAL_CAN_SEND_PERIOD_STOP_REPEATING}) == 1);
}

TEST_CASE("CAN replacement reserves both frames through stop and start",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  HAL_CANMessage message{};
  REQUIRE(
      can::ReplaceRepeatingPacket(device.handle, 10, &message, 20, &status));
  struct State {
    HAL_CANHandle handle;
    bool reject;
    int stops = 0;
    int starts = 0;
    std::vector<int32_t> nested;
  } state{device.handle, GENERATE(false, true), 0, 0, {}};
  CAPTURE(state.reject);
  int expectedStops = state.reject ? 2 : 1;
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage* msg,
         int32_t period, int32_t* status) {
        auto& s = *static_cast<State*>(param);
        if (period == 0) {
          return;
        }
        if (period < 0) {
          ++s.stops;
          if (s.reject) {
            *status = HAL_CAN_BUFFER_OVERRUN;
          }
        } else {
          ++s.starts;
          *status = HAL_WARN_CANSessionMux_TxQueueFull;
        }
        int32_t nested = 0;
        for (int api : {10, 11, 12}) {
          HAL_WriteCANPacket(s.handle, api, msg, &nested);
          s.nested.push_back(nested);
        }
        can::ReplaceRepeatingPacket(s.handle, 13, msg, 20, &nested);
        s.nested.push_back(nested);
      },
      &state)};
  if (state.reject) {
    CHECK_FALSE(
        can::ReplaceRepeatingPacket(device.handle, 11, &message, 10, &status));
    CHECK(status == HAL_CAN_BUFFER_OVERRUN);
    CHECK(state.starts == 0);
    state.reject = false;
  }
  CHECK(can::ReplaceRepeatingPacket(device.handle, 11, &message, 10, &status));
  CHECK(status == HAL_WARN_CANSessionMux_TxQueueFull);
  CHECK(state.starts == 1);
  CHECK(state.stops == expectedStops);
  REQUIRE(state.nested.size() == 4u * (state.stops + state.starts));
  for (size_t i = 0; i < state.nested.size(); ++i) {
    CHECK(state.nested[i] == (i % 4 == 2 ? 0 : HAL_INCOMPATIBLE_STATE));
  }
}

TEST_CASE("CAN close during a transition completes after the last listener",
          "[hal][can]") {
  int32_t status = 0;
  struct State {
    HAL_CANHandle handle;
    bool onStop;
    std::vector<int> events;
    bool closed = false;
  } state{HAL_INVALID_HANDLE, GENERATE(false, true), {}};
  CANTestStore device{0, 3, &status, [&] { state.events.push_back(0); }};
  state.handle = device.handle;
  REQUIRE(status == 0);
  HAL_CANMessage message{};
  REQUIRE(
      can::ReplaceRepeatingPacket(device.handle, 10, &message, 20, &status));
  CAPTURE(state.onStop);
  CANSendCallbackStore closer{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t period, int32_t*) {
        auto& s = *static_cast<State*>(param);
        if (!s.closed && (period < 0) == s.onStop) {
          s.closed = true;
          HAL_CleanCAN(s.handle);
        }
      },
      &state)};
  CANSendCallbackStore listener{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t period,
         int32_t*) { static_cast<State*>(param)->events.push_back(period); },
      &state)};
  CHECK_FALSE(
      can::ReplaceRepeatingPacket(device.handle, 11, &message, 10, &status));
  CHECK(status == HAL_HANDLE_ERROR);
  if (state.onStop) {
    CHECK(state.events == std::vector<int>{-1, 0});
  } else {
    CHECK(state.events == std::vector<int>{-1, 10, -1, 0});
  }
}

TEST_CASE("CAN cleanup drains nested sends before releasing the device",
          "[hal][can]") {
  int32_t status = 0;
  struct State {
    HAL_CANHandle handle;
    int32_t nested = 0;
    std::vector<int> events;
  } state{HAL_INVALID_HANDLE, 0, {}};
  CANTestStore device{0, 3, &status, [&] { state.events.push_back(1); }};
  state.handle = device.handle;
  REQUIRE(status == 0);
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage* msg,
         int32_t period, int32_t*) {
        auto& s = *static_cast<State*>(param);
        if (period > 0) {
          HAL_WriteCANPacket(s.handle, 11, msg, &s.nested);
        } else if (period == 0) {
          HAL_CleanCAN(s.handle);
        }
        s.events.push_back(period);
      },
      &state)};
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(device.handle, 10, &message, 20, &status);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(state.nested == HAL_HANDLE_ERROR);
  CHECK(state.events == std::vector<int>{0, 20, -1, 1});
}

TEST_CASE("CAN raw sends replace only the addressed timer", "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  CANSendLog log;
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(device.handle, 42, &message, 20, &status);
  REQUIRE(status == 0);
  REQUIRE(log.writes.size() == 1);
  auto id = log.writes.front().first;
  int period = GENERATE(HAL_CAN_SEND_PERIOD_STOP_REPEATING,
                        HAL_CAN_SEND_PERIOD_NO_REPEAT, 10);
  CAPTURE(period);
  SECTION("Same bus and ID") {
    HAL_CAN_SendMessage(0, id, &message, period, &status);
    REQUIRE(status == 0);
    log.writes.clear();
    HAL_CleanCAN(device.handle);
    CHECK(log.writes.empty());
  }
  SECTION("Different bus or frame type") {
    HAL_CAN_SendMessage(1, id, &message, period, &status);
    REQUIRE(status == 0);
    HAL_CAN_SendMessage(0, id | HAL_CAN_IS_FRAME_REMOTE, &message, period,
                        &status);
    REQUIRE(status == 0);
    log.writes.clear();
    HAL_CleanCAN(device.handle);
    REQUIRE(log.writes.size() == 1);
    CHECK(log.writes.front() ==
          std::pair{id, HAL_CAN_SEND_PERIOD_STOP_REPEATING});
  }
}

TEST_CASE("CAN payload limits are enforced before replacing a timer",
          "[hal][can]") {
  int32_t status = 0;
  int bus = GENERATE(0, 5);
  bool raw = GENERATE(false, true);
  CAPTURE(bus, raw);
  CANTestStore first{bus, 3, &status};
  CANTestStore second{bus, 3, &status};
  REQUIRE(status == 0);
  CANSendLog log;
  HAL_CANMessage message{};
  message.dataSize = 8;
  HAL_WriteCANPacketRepeating(first.handle, 42, &message, 20, &status);
  REQUIRE(status == 0);
  REQUIRE(log.writes.size() == 1);
  auto id = log.writes.front().first;
  auto replace = [&] {
    if (raw) {
      HAL_CAN_SendMessage(bus, id, &message, 10, &status);
    } else {
      HAL_WriteCANPacketRepeating(second.handle, 42, &message, 10, &status);
    }
  };
  message.dataSize = 9;
  replace();
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  message.flags = HAL_CAN_FD_DATALENGTH;
  message.dataSize = 65;
  replace();
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  HAL_CleanCAN(first.handle);
  REQUIRE(log.writes.size() == 2);
  CHECK(log.writes.back() == std::pair{id, HAL_CAN_SEND_PERIOD_STOP_REPEATING});
  message.dataSize = 64;
  replace();
  CHECK(status == (bus == 0 ? 0 : HAL_PARAMETER_OUT_OF_RANGE));
}

TEST_CASE("CAN close wakes a writer waiting for the callback's frame",
          "[hal][can]") {
  using namespace std::chrono_literals;
  int32_t status = 0;
  CANTestStore first{0, 3, &status};
  CANTestStore other{0, 3, &status};
  REQUIRE(status == 0);
  bool same = GENERATE(false, true);
  CAPTURE(same);
  struct State {
    HAL_CANHandle target;
    std::binary_semaphore start{0};
    std::binary_semaphore writing{0};
    std::binary_semaphore done{0};
    bool finished = false;
    int calls = 0;
  } state{same ? first.handle : other.handle};
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t, int32_t*) {
        auto& s = *static_cast<State*>(param);
        if (++s.calls != 1) {
          return;
        }
        s.start.release();
        if (!s.writing.try_acquire_for(30s)) {
          return;
        }
        HAL_CleanCAN(s.target);
        s.finished = s.done.try_acquire_for(30s);
      },
      &state)};
  HAL_CANMessage message{};
  int32_t writeStatus = 0;
  bool waited = false;
  std::thread writer{[&] {
    if (state.start.try_acquire_for(30s)) {
      waited = wpi::util::detail::ObserveWait(state.writing, [&] {
        HAL_WriteCANPacket(state.target, 42, &message, &writeStatus);
      });
      state.done.release();
    }
  }};
  HAL_WriteCANPacket(first.handle, 42, &message, &status);
  writer.join();
  CHECK(waited);
  CHECK(state.finished);
  CHECK(state.calls == 1);
  CHECK(status == (same ? HAL_HANDLE_ERROR : 0));
  CHECK(writeStatus == HAL_HANDLE_ERROR);
}

TEST_CASE("CAN reset wakes writers on every bus before stopping timers",
          "[hal][can]") {
  using namespace std::chrono_literals;
  int32_t status = 0;
  CANTestStore first{0, 3, &status};
  CANTestStore second{1, 3, &status};
  REQUIRE(status == 0);
  // Exercise both handle orders regardless of which bus reset visits first.
  bool reverse = GENERATE(false, true);
  CAPTURE(reverse);
  auto writer = reverse ? second.handle : first.handle;
  auto timer = reverse ? first.handle : second.handle;
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(timer, 42, &message, 20, &status);
  REQUIRE(status == 0);
  struct State {
    std::binary_semaphore start{0};
    std::binary_semaphore writing{0};
    std::binary_semaphore done{0};
    bool finished = false;
  } state;
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t period, int32_t*) {
        auto& s = *static_cast<State*>(param);
        if (period == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
          s.finished = s.done.try_acquire_for(30s);
          return;
        }
        s.start.release();
        if (s.writing.try_acquire_for(30s)) {
          HandleBase::ResetGlobalHandles();
        }
      },
      &state)};
  int32_t writeStatus = 0;
  bool waited = false;
  std::thread waiting{[&] {
    if (state.start.try_acquire_for(30s)) {
      waited = wpi::util::detail::ObserveWait(state.writing, [&] {
        HAL_WriteCANPacket(writer, 42, &message, &writeStatus);
      });
      state.done.release();
    }
  }};
  HAL_WriteCANPacket(writer, 42, &message, &status);
  waiting.join();
  CHECK(waited);
  CHECK(state.finished);
  CHECK(writeStatus == HAL_HANDLE_ERROR);
  CHECK(status == HAL_HANDLE_ERROR);
}

TEST_CASE("CAN cleanup waits for an active one-shot", "[hal][can]") {
  using namespace std::chrono_literals;
  bool reset = GENERATE(false, true);
  CAPTURE(reset);
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  struct State {
    HAL_CANHandle handle;
    std::binary_semaphore sending{0};
    std::binary_semaphore resume{0};
    std::atomic<bool> finished{false};
    int32_t readStatus = 0;
  } state{device.handle};
  CANSendCallbackStore callback{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t, int32_t*) {
        auto& state = *static_cast<State*>(param);
        state.sending.release();
        state.resume.acquire();
        // The handle must already be invalid while this send is still active.
        HAL_CANReceiveMessage sample{};
        HAL_ReadCANPacketNew(state.handle, 42, &sample, &state.readStatus);
        state.finished = true;
      },
      &state)};
  std::thread writer{[&] {
    HAL_CANMessage message{};
    HAL_WriteCANPacket(device.handle, 42, &message, &status);
  }};
  bool sending = state.sending.try_acquire_for(30s);
  // Release the send only when cleanup sees it in flight under the bus lock.
  bool waited = wpi::util::detail::ObserveWait(state.resume, [&] {
    if (reset) {
      HandleBase::ResetGlobalHandles();
    } else {
      HAL_CleanCAN(device.handle);
    }
  });
  bool finished = state.finished;
  writer.join();
  CHECK(sending);
  CHECK(waited);
  CHECK(finished);
  CHECK(state.readStatus == HAL_HANDLE_ERROR);
  CHECK(status == HAL_HANDLE_ERROR);
}

TEST_CASE("CAN cleanup during a send stops the timer after delivery",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  struct State {
    HAL_CANHandle handle;
    bool reset;
    bool closed = false;
  } state{device.handle, GENERATE(false, true)};
  CAPTURE(state.reset);
  CANSendCallbackStore closer{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t periodMs, int32_t*) {
        auto& state = *static_cast<State*>(param);
        if (periodMs > 0 && !state.closed) {
          state.closed = true;
          if (state.reset) {
            HandleBase::ResetGlobalHandles();
          } else {
            HAL_CleanCAN(state.handle);
          }
        }
      },
      &state)};
  // A later callback still sees the original send after the close.
  std::vector<int> periods;
  CANSendCallbackStore scheduler{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t periodMs, int32_t*) {
        static_cast<std::vector<int>*>(param)->push_back(periodMs);
      },
      &periods)};
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(device.handle, 42, &message, 20, &status);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(periods == std::vector<int>{20, HAL_CAN_SEND_PERIOD_STOP_REPEATING});

  periods.clear();
  CANTestStore replacement{0, 3, &status};
  HAL_WriteCANPacketRepeating(replacement.handle, 42, &message, 10, &status);
  REQUIRE(status == 0);
  HAL_CleanCAN(device.handle);
  CHECK(periods == std::vector<int>{10});
}

TEST_CASE("CAN cleanup stops repeats while a read still holds the device",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  struct State {
    HAL_CANHandle handle;
    bool reset;
    int stops = 0;
    int stopsDuringRead = 0;
  } state{device.handle, GENERATE(false, true)};
  CAPTURE(state.reset);
  CANSendCallbackStore send{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t periodMs, int32_t*) {
        if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
          ++static_cast<State*>(param)->stops;
        }
      },
      &state)};
  CANReceiveCallbackStore receive{HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t,
         HAL_CANReceiveMessage* message, int32_t* status) {
        auto& state = *static_cast<State*>(param);
        if (state.reset) {
          HandleBase::ResetGlobalHandles();
        } else {
          HAL_CleanCAN(state.handle);
        }
        state.stopsDuringRead = state.stops;
        message->message.dataSize = 1;
        *status = 0;
      },
      &state)};
  HAL_CANMessage message{};
  HAL_WriteCANPacketRepeating(device.handle, 42, &message, 20, &status);
  REQUIRE(status == 0);
  HAL_CANReceiveMessage sample{};
  HAL_ReadCANPacketLatest(device.handle, 42, &sample, &status);
  CHECK(status == HAL_HANDLE_ERROR);
  CHECK(state.stopsDuringRead == 1);
  CHECK(state.stops == 1);
}

TEST_CASE("CAN receive cleanup and nested reads cannot block each other",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore reader{0, 1, &status};
  CANTestStore sender{0, 2, &status};
  REQUIRE(status == 0);
  struct State {
    HAL_CANHandle reader;
    HAL_CANHandle sender;
    std::binary_semaphore receiving{0};
    std::binary_semaphore sending{0};
    std::binary_semaphore closed{0};
    std::binary_semaphore finished{0};
    int32_t nestedStatus = 0;
    bool finishedDuringReceive = false;
  } state{reader.handle, sender.handle};

  CANReceiveCallbackStore receive{HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t id,
         HAL_CANReceiveMessage* message, int32_t*) {
        if ((id & 0x3f) != 1) {
          message->message.dataSize = 1;
          return;
        }
        auto& state = *static_cast<State*>(param);
        state.receiving.release();
        if (state.sending.try_acquire_for(std::chrono::seconds{30})) {
          HAL_CleanCAN(state.reader);
          state.closed.release();
          state.finishedDuringReceive =
              state.finished.try_acquire_for(std::chrono::seconds{30});
        }
      },
      &state)};
  CANSendCallbackStore send{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t, int32_t*) {
        auto& state = *static_cast<State*>(param);
        state.sending.release();
        if (state.closed.try_acquire_for(std::chrono::seconds{30})) {
          HAL_CANReceiveMessage sample{};
          HAL_ReadCANPacketLatest(state.sender, 42, &sample,
                                  &state.nestedStatus);
          state.finished.release();
        }
      },
      &state)};

  int32_t readStatus = 0;
  std::thread reading{[&] {
    HAL_CANReceiveMessage sample{};
    HAL_ReadCANPacketLatest(reader.handle, 42, &sample, &readStatus);
  }};
  bool receiving = state.receiving.try_acquire_for(std::chrono::seconds{30});
  HAL_CANMessage message{};
  HAL_WriteCANPacket(sender.handle, 42, &message, &status);
  reading.join();
  CHECK(receiving);
  CHECK(status == 0);
  CHECK(readStatus == HAL_HANDLE_ERROR);
  CHECK(state.finishedDuringReceive);
  CHECK(state.nestedStatus == 0);
}

TEST_CASE("CAN timeout checks the age of both new and cached packets",
          "[hal][can]") {
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  bool delivered = false;
  CANReceiveCallbackStore callback{HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t,
         HAL_CANReceiveMessage* message, int32_t* status) {
        if (std::exchange(*static_cast<bool*>(param), true)) {
          *status = HAL_ERR_CANSessionMux_MessageNotFound;
          return;
        }
        message->timeStamp = wpi::util::Now() - 200'000'000;
        message->message.dataSize = 1;
        message->message.data[0] = 17;
        *status = 0;
      },
      &delivered)};
  HAL_CANReceiveMessage sample{};
  HAL_ReadCANPacketTimeout(device.handle, 42, &sample, 100, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  HAL_ReadCANPacketTimeout(device.handle, 42, &sample, 100, &status);
  CHECK(status == HAL_CAN_TIMEOUT);
  HAL_ReadCANPacketLatest(device.handle, 42, &sample, &status);
  REQUIRE(status == 0);
  CHECK(sample.message.data[0] == 17);
}

TEST_CASE("A CAN read nested in a send reserves only its own ID",
          "[hal][can]") {
  using namespace std::chrono_literals;
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  struct State {
    HAL_CANHandle handle;
    std::binary_semaphore start{0};
    std::binary_semaphore done{0};
    bool finished = false;
    int32_t conflict = 0;
  } state{device.handle};
  CANReceiveCallbackStore receive{HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t id,
         HAL_CANReceiveMessage* message, int32_t*) {
        auto& s = *static_cast<State*>(param);
        if (((id >> 6) & 0x3ff) == 41) {
          s.start.release();
          s.finished = s.done.try_acquire_for(30s);
        } else {
          // This callback cannot wait for the read that is waiting for us.
          HAL_CANReceiveMessage nested{};
          HAL_ReadCANPacketNew(s.handle, 41, &nested, &s.conflict);
        }
        message->message.dataSize = 1;
      },
      &state)};
  CANSendCallbackStore send{HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t, int32_t* status) {
        HAL_CANReceiveMessage sample{};
        HAL_ReadCANPacketNew(static_cast<State*>(param)->handle, 41, &sample,
                             status);
      },
      &state)};
  int32_t readStatus = HAL_HANDLE_ERROR;
  std::thread reader{[&] {
    if (state.start.try_acquire_for(30s)) {
      HAL_CANReceiveMessage sample{};
      HAL_ReadCANPacketNew(device.handle, 42, &sample, &readStatus);
      state.done.release();
    }
  }};
  HAL_CANMessage message{};
  HAL_WriteCANPacket(device.handle, 40, &message, &status);
  reader.join();
  CHECK(status == 0);
  CHECK(readStatus == 0);
  CHECK(state.finished);
  CHECK(state.conflict == HAL_INCOMPATIBLE_STATE);
}

TEST_CASE("CAN latest follows delivery order when readers race in one tick",
          "[hal][can]") {
  using namespace std::chrono_literals;
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  struct State {
    std::binary_semaphore start{0};
    std::binary_semaphore reading{0};
    std::atomic<int> deliveries{0};
    bool queued = false;
  } state;
  {
    CANReceiveCallbackStore callback{HALSIM_RegisterCanReceiveMessageCallback(
        [](const char*, void* param, int32_t, uint32_t,
           HAL_CANReceiveMessage* message, int32_t*) {
          auto& s = *static_cast<State*>(param);
          int delivery = ++s.deliveries;
          if (delivery == 1) {
            s.start.release();
            s.queued = s.reading.try_acquire_for(30s);
          }
          message->timeStamp = 123;
          message->message.dataSize = 1;
          message->message.data[0] = delivery;
        },
        &state)};
    int32_t workerStatus = HAL_HANDLE_ERROR;
    HAL_CANReceiveMessage second{};
    bool waited = false;
    std::thread reader{[&] {
      if (state.start.try_acquire_for(30s)) {
        waited = wpi::util::detail::ObserveWait(state.reading, [&] {
          HAL_ReadCANPacketLatest(device.handle, 42, &second, &workerStatus);
        });
      }
    }};
    HAL_CANReceiveMessage first{};
    HAL_ReadCANPacketLatest(device.handle, 42, &first, &status);
    reader.join();
    CHECK(waited);
    REQUIRE(status == 0);
    REQUIRE(workerStatus == 0);
    CHECK(state.queued);
    CHECK(first.message.data[0] == 1);
    CHECK(second.message.data[0] == 2);
  }
  HAL_CANReceiveMessage cached{};
  HAL_ReadCANPacketLatest(device.handle, 42, &cached, &status);
  REQUIRE(status == 0);
  CHECK(cached.message.data[0] == 2);
}

TEST_CASE(
    "CAN close and reset wake queued readers without consuming a new packet",
    "[hal][can]") {
  using namespace std::chrono_literals;
  int32_t status = 0;
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  struct State {
    HAL_CANHandle handle;
    bool reset;
    std::binary_semaphore start{0};
    std::binary_semaphore reading{0};
    std::binary_semaphore done{0};
    std::atomic<int> calls{0};
    std::optional<CANTestStore> reopened{};
    std::atomic<bool> available{false};
    bool finished = false;
  } state{device.handle, GENERATE(false, true)};
  CAPTURE(state.reset);
  CANReceiveCallbackStore callback{HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t,
         HAL_CANReceiveMessage* message, int32_t*) {
        auto& s = *static_cast<State*>(param);
        if (++s.calls != 1) {
          if (s.available.exchange(false)) {
            message->message.dataSize = 1;
            message->message.data[0] = 17;
          }
          return;
        }
        s.start.release();
        if (!s.reading.try_acquire_for(30s)) {
          return;
        }
        if (s.reset) {
          HandleBase::ResetGlobalHandles();
        } else {
          HAL_CleanCAN(s.handle);
        }
        int32_t status = 0;
        s.reopened.emplace(0, 3, &status);
        s.available = true;
        s.finished = s.done.try_acquire_for(30s);
      },
      &state)};
  int32_t readStatus = 0;
  bool waited = false;
  std::thread reader{[&] {
    if (state.start.try_acquire_for(30s)) {
      HAL_CANReceiveMessage sample{};
      waited = wpi::util::detail::ObserveWait(state.reading, [&] {
        HAL_ReadCANPacketLatest(device.handle, 42, &sample, &readStatus);
      });
      state.done.release();
    }
  }};
  HAL_CANReceiveMessage sample{};
  HAL_ReadCANPacketNew(device.handle, 42, &sample, &status);
  reader.join();
  CHECK(waited);
  CHECK(state.calls.load() == 1);
  CHECK(state.finished);
  CHECK(readStatus == HAL_HANDLE_ERROR);
  CHECK(status == HAL_HANDLE_ERROR);
  REQUIRE(state.reopened);
  HAL_ReadCANPacketNew(state.reopened->handle, 42, &sample, &status);
  REQUIRE(status == 0);
  CHECK(sample.message.data[0] == 17);
}

TEST_CASE("CAN cache preserves delivery order and receive errors",
          "[hal][can]") {
  int32_t status = 0;
  // Keep the cached packet fresh through the nested reads and error cases.
  bool paused = HALSIM_IsTimingPaused();
  HALSIM_PauseTiming();
  wpi::util::scope_exit restoreTiming{[paused] {
    if (!paused) {
      HALSIM_ResumeTiming();
    }
  }};
  CANTestStore device{0, 3, &status};
  REQUIRE(status == 0);
  struct State {
    HAL_CANHandle handle;
    int64_t timestamp = wpi::util::Now();
    int32_t error = 0;
    int32_t nestedStatus = 0;
    int delivery = 0;
  } state{device.handle};
  CANReceiveCallbackStore callback{HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t,
         HAL_CANReceiveMessage* message, int32_t* status) {
        auto& s = *static_cast<State*>(param);
        *status = s.error;
        if (s.error != 0) {
          return;
        }
        message->timeStamp = s.timestamp;
        message->message.dataSize = 1;
        message->message.data[0] = ++s.delivery;
        if (s.delivery == 1) {
          // A nested reader delivers a second packet in the same clock tick.
          HAL_CANReceiveMessage nested{};
          HAL_ReadCANPacketNew(s.handle, 42, &nested, &s.nestedStatus);
        }
      },
      &state)};
  HAL_CANReceiveMessage sample{};
  HAL_ReadCANPacketLatest(device.handle, 42, &sample, &status);
  REQUIRE(state.nestedStatus == 0);
  REQUIRE(status == 0);
  CHECK(sample.message.data[0] == 2);
  --state.timestamp;
  HAL_ReadCANPacketNew(device.handle, 42, &sample, &status);
  REQUIRE(status == 0);
  CHECK(sample.message.data[0] == 3);
  state.error = HAL_ERR_CANSessionMux_NotInitialized;
  HAL_ReadCANPacketLatest(device.handle, 42, &sample, &status);
  CHECK(status == state.error);
  status = 0;
  HAL_ReadCANPacketTimeout(device.handle, 42, &sample, 1000, &status);
  CHECK(status == state.error);
  state.error = HAL_ERR_CANSessionMux_MessageNotFound;
  status = 0;
  HAL_ReadCANPacketNew(device.handle, 42, &sample, &status);
  CHECK(status == state.error);
  status = 0;
  HAL_ReadCANPacketTimeout(device.handle, 42, &sample, 1000, &status);
  REQUIRE(status == 0);
  CHECK(sample.message.data[0] == 2);
}
}  // namespace wpi::hal
