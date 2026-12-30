// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <atomic>
#include <chrono>
#include <semaphore>
#include <string>
#include <thread>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/hal/CTREPCM.h"
#include "wpi/hal/DriverStation.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/I2C.h"
#include "wpi/hal/Power.h"
#include "wpi/hal/simulation/CTREPCMData.h"
#include "wpi/hal/simulation/DIOData.h"
#include "wpi/hal/simulation/DriverStationData.h"
#include "wpi/hal/simulation/I2CData.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/hal/simulation/SystemcoreData.h"
#include "wpi/util/detail/WaitSignal.hpp"
#include "wpi/util/string.hpp"

namespace {
using namespace std::chrono_literals;

// A lock regression can prevent the peer from ever reaching the release.
struct Gate {
  std::binary_semaphore entered{0};
  std::binary_semaphore release{0};
  std::atomic<bool> completed{false};

  void Wait(std::chrono::steady_clock::time_point deadline =
                std::chrono::steady_clock::now() + 30s) {
    entered.release();
    completed = release.try_acquire_until(deadline);
  }
};

TEST_CASE("DIO callbacks can read another channel during notification",
          "[hal][simcallbacks]") {
  HALSIM_ResetDIOData(0);
  HALSIM_ResetDIOData(1);
  Gate gate;
  int first = HALSIM_RegisterDIOValueCallback(
      0,
      [](const char*, void* param, const HAL_Value*) {
        static_cast<Gate*>(param)->Wait();
      },
      &gate, false);
  int second = HALSIM_RegisterDIOValueCallback(
      1,
      [](const char*, void* param, const HAL_Value*) {
        if (!HALSIM_GetDIOValue(0)) {
          static_cast<Gate*>(param)->release.release();
        }
      },
      &gate, false);
  std::thread writer{[] { HALSIM_SetDIOValue(0, false); }};
  bool entered = gate.entered.try_acquire_for(30s);
  HALSIM_SetDIOValue(1, false);
  writer.join();
  HALSIM_CancelDIOValueCallback(0, first);
  HALSIM_CancelDIOValueCallback(1, second);
  HALSIM_ResetDIOData(0);
  HALSIM_ResetDIOData(1);
  CHECK(entered);
  CHECK(gate.completed);
}

TEST_CASE("I2C callbacks can synchronously read a busy port",
          "[hal][simcallbacks]") {
  Gate gate;
  int first = HALSIM_RegisterI2CReadCallback(
      0,
      [](const char*, void* param, uint8_t* data, unsigned int count) {
        if (count == 2) {
          static_cast<Gate*>(param)->Wait();
        }
        data[0] = 42;
      },
      &gate);
  int second = HALSIM_RegisterI2CReadCallback(
      1,
      [](const char*, void* param, uint8_t* data, unsigned int) {
        HAL_ReadI2C(HAL_I2C_PORT_0, 10, data, 1);
        static_cast<Gate*>(param)->release.release();
      },
      &gate);
  uint8_t outer[2]{};
  std::thread reader{[&] { HAL_ReadI2C(HAL_I2C_PORT_0, 10, outer, 2); }};
  bool entered = gate.entered.try_acquire_for(30s);
  uint8_t nested = 0;
  HAL_ReadI2C(HAL_I2C_PORT_1, 10, &nested, 1);
  reader.join();
  HALSIM_CancelI2CReadCallback(0, first);
  HALSIM_CancelI2CReadCallback(1, second);
  CHECK(entered);
  CHECK(gate.completed);
  CHECK(outer[0] == 42);
  CHECK(nested == 42);
}

TEST_CASE("Simulation periodic callbacks can change the listener list",
          "[hal][simcallbacks]") {
  struct State {
    int current;
    int later;
    int replacement = 0;
    int calls = 0;
    int skipped = 0;
  } state{};
  state.current = HALSIM_RegisterSimPeriodicBeforeCallback(
      [](void* param) {
        auto& s = *static_cast<State*>(param);
        HALSIM_CancelSimPeriodicBeforeCallback(s.current);
        HALSIM_CancelSimPeriodicBeforeCallback(s.later);
        s.replacement = HALSIM_RegisterSimPeriodicBeforeCallback(
            [](void* p) { ++*static_cast<int*>(p); }, &s.calls);
      },
      &state);
  state.later = HALSIM_RegisterSimPeriodicBeforeCallback(
      [](void* p) { ++*static_cast<int*>(p); }, &state.skipped);
  HAL_SimPeriodicBefore();
  CHECK(state.skipped == 0);
  CHECK(state.calls == 0);
  HAL_SimPeriodicBefore();
  HALSIM_CancelSimPeriodicBeforeCallback(state.replacement);
  CHECK(state.calls == 1);
}

TEST_CASE(
    "Reset during notification cannot deliver an old event to a new listener",
    "[hal][simcallbacks]") {
  HALSIM_ResetDIOData(2);
  struct State {
    int replacement = 0;
    int calls = 0;
  } state;
  int old = HALSIM_RegisterDIOValueCallback(
      2,
      [](const char*, void* p, const HAL_Value*) {
        auto& state = *static_cast<State*>(p);
        HALSIM_ResetDIOData(2);
        state.replacement = HALSIM_RegisterDIOValueCallback(
            2,
            [](const char*, void* p, const HAL_Value*) {
              ++*static_cast<int*>(p);
            },
            &state.calls, false);
      },
      &state, false);
  HALSIM_SetDIOValue(2, false);
  CHECK(state.calls == 0);
  HALSIM_CancelDIOValueCallback(2, old);
  HALSIM_SetDIOValue(2, false);
  HALSIM_CancelDIOValueCallback(2, state.replacement);
  HALSIM_ResetDIOData(2);
  CHECK(state.calls == 1);
}

TEST_CASE("Cancellation and reset drain active simulation callbacks",
          "[hal][simcallbacks]") {
  bool reset = GENERATE(false, true);
  bool initial = reset && GENERATE(false, true);
  CAPTURE(reset, initial);
  HALSIM_ResetDIOData(3);
  Gate gate;
  int uid = 0;
  auto subscribe = [&] {
    uid = HALSIM_RegisterDIOValueCallback(
        3,
        [](const char*, void* p, const HAL_Value*) {
          static_cast<Gate*>(p)->Wait();
        },
        &gate, initial);
  };
  if (!initial) {
    subscribe();
  }
  std::thread invoke{[&] {
    if (initial) {
      subscribe();
    } else {
      HALSIM_SetDIOValue(3, false);
    }
  }};
  bool entered = gate.entered.try_acquire_for(30s);
  // Release the invocation only when cancellation or reset starts draining it.
  bool waited = wpi::util::detail::ObserveWait(gate.release, [&] {
    if (reset) {
      HALSIM_ResetDIOData(3);
    } else {
      HALSIM_CancelDIOValueCallback(3, uid);
    }
  });
  bool completedOnReturn = gate.completed;
  invoke.join();
  HALSIM_ResetDIOData(3);
  CHECK(entered);
  CHECK(waited);
  CHECK(completedOnReturn);
}

TEST_CASE("Self-cancellation drains other invocations after an external reset",
          "[hal][simcallbacks]") {
  HALSIM_ResetDIOData(4);
  HALSIM_SetDIOValue(4, false);
  struct State {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + 30s;
    Gate pinned;
    Gate cancel;
    bool removed = false;
    bool cancelWaited = false;
    bool completedOnReturn = false;
    int uid = 0;
  } state;
  state.uid = HALSIM_RegisterDIOValueCallback(
      4,
      [](const char*, void* param, const HAL_Value* value) {
        auto& s = *static_cast<State*>(param);
        if (value->data.v_boolean) {
          s.pinned.Wait(s.deadline);
        } else {
          s.cancel.Wait(s.deadline);
          if (!s.cancel.completed) {
            return;
          }
          // Reset restores the default and detaches listeners under one lock.
          s.removed = HALSIM_GetDIOValue(4);
          s.cancelWaited = wpi::util::detail::ObserveWait(
              s.pinned.release,
              [&] { HALSIM_CancelDIOValueCallback(4, s.uid); });
          s.completedOnReturn = s.pinned.completed;
        }
      },
      &state, false);
  std::thread first{[] { HALSIM_SetDIOValue(4, true); }};
  bool pinned = state.pinned.entered.try_acquire_until(state.deadline);
  std::thread second{[] { HALSIM_SetDIOValue(4, false); }};
  bool entered = state.cancel.entered.try_acquire_until(state.deadline);
  // Start self-cancellation while reset is draining both invocations. The
  // pinned invocation stays active until self-cancellation also waits for it.
  bool resetWaited = wpi::util::detail::ObserveWait(
      state.cancel.release, [] { HALSIM_ResetDIOData(4); });
  first.join();
  second.join();
  CHECK(pinned);
  CHECK(entered);
  CHECK(resetWaited);
  CHECK(state.cancel.completed);
  CHECK(state.removed);
  CHECK(state.cancelWaited);
  CHECK(state.completedOnReturn);
}

TEST_CASE("Two concurrent invocations can both cancel themselves",
          "[hal][simcallbacks]") {
  struct State {
    int uid = 0;
    std::atomic<int> calls{0};
    std::binary_semaphore first{0}, second{0};
    bool concurrent = false;
  } state;
  state.uid = HALSIM_RegisterSimPeriodicAfterCallback(
      [](void* param) {
        auto& s = *static_cast<State*>(param);
        if (++s.calls == 1) {
          s.first.release();
          s.concurrent = s.second.try_acquire_for(30s);
        } else {
          s.second.release();
        }
        HALSIM_CancelSimPeriodicAfterCallback(s.uid);
      },
      &state);
  std::thread first{HAL_SimPeriodicAfter};
  bool entered = state.first.try_acquire_for(30s);
  HAL_SimPeriodicAfter();
  first.join();
  HAL_SimPeriodicAfter();
  CHECK(entered);
  CHECK(state.concurrent);
  CHECK(state.calls.load() == 2);
}

TEST_CASE("Brownout callbacks release both locks before delivery",
          "[hal][simcallbacks]") {
  HALSIM_ResetSystemcoreData();
  Gate gate;
  auto uid = HALSIM_RegisterSystemcoreBrownoutVoltageCallback(
      [](const char*, void* param, const HAL_Value*) {
        static_cast<Gate*>(param)->Wait();
      },
      &gate, false);
  int32_t status = 0;
  std::thread writer{[&] { HAL_SetBrownoutVoltages(7.0, 8.0, &status); }};
  bool entered = gate.entered.try_acquire_for(30s);
  auto brownout = HALSIM_GetSystemcoreBrownoutVoltage();
  auto recovery = HALSIM_GetSystemcoreBrownoutRecoveryVoltage();
  gate.release.release();
  writer.join();
  HALSIM_CancelSystemcoreBrownoutVoltageCallback(uid);
  HALSIM_ResetSystemcoreData();
  CHECK(entered);
  CHECK(gate.completed);
  CHECK(status == 0);
  CHECK(brownout == 7.0);
  CHECK(recovery == 8.0);
}

TEST_CASE(
    "Serial number callbacks retain the original string during a nested set",
    "[hal][simcallbacks]") {
  WPI_String original;
  WPI_InitString(&original, "original");
  HALSIM_SetSystemcoreSerialNumber(&original);
  std::string seen;
  auto uid = HALSIM_RegisterSystemcoreSerialNumberCallback(
      [](const char*, void* param, const char* data, size_t size) {
        if (size == 8) {
          WPI_String replacement;
          WPI_InitString(&replacement, "new");
          HALSIM_SetSystemcoreSerialNumber(&replacement);
          static_cast<std::string*>(param)->assign(data, size);
        }
      },
      &seen, true);
  HALSIM_CancelSystemcoreSerialNumberCallback(uid);
  HALSIM_ResetSystemcoreData();
  CHECK(seen == "original");
}

TEST_CASE(
    "Joystick notifications retain the original value during a nested set",
    "[hal][simcallbacks]") {
  HALSIM_SetJoystickAxis(0, 1, 0);
  struct State {
    int calls = 0;
    float initial = 0;
    float current = 0;
  } state;
  int uid = HALSIM_RegisterJoystickAxesCallback(
      0,
      [](const char*, void* p, int32_t stick, const HAL_JoystickAxes* axes) {
        auto& s = *static_cast<State*>(p);
        if (++s.calls == 1) {
          HALSIM_SetJoystickAxis(stick, 1, 0.75);
          s.initial = axes->axes[1];
          HAL_JoystickAxes latest{};
          HALSIM_GetJoystickAxes(stick, &latest);
          s.current = latest.axes[1];
        }
      },
      &state, true);
  HALSIM_CancelJoystickAxesCallback(uid);
  HALSIM_SetJoystickAxis(0, 1, 0);
  CHECK(state.calls == 2);
  CHECK(state.initial == 0);
  CHECK(state.current == 0.75f);
}

TEST_CASE("Joystick registration sees reset data while old callbacks drain",
          "[hal][simcallbacks]") {
  HALSIM_ResetDriverStationData();
  struct State {
    Gate gate;
    bool notified = false;
  } state;
  HALSIM_RegisterJoystickAxesCallback(
      0,
      [](const char*, void* p, int32_t, const HAL_JoystickAxes* axes) {
        auto& s = *static_cast<State*>(p);
        if (axes->available) {
          s.notified = true;
        } else {
          // A reset holding the joystick lock would block registration below.
          s.gate.Wait();
        }
      },
      &state, false);
  std::thread writer{[] { HALSIM_SetJoystickAxis(0, 0, 0.75); }};
  if (!state.gate.entered.try_acquire_for(30s)) {
    state.gate.release.release();
    writer.join();
    HALSIM_ResetDriverStationData();
    FAIL("The joystick callback did not start");
  }
  std::binary_semaphore draining{0};
  bool waited = false;
  bool completedOnReturn = false;
  std::thread reset{[&] {
    waited =
        wpi::util::detail::ObserveWait(draining, HALSIM_ResetDriverStationData);
    completedOnReturn = state.gate.completed;
  }};

  // The old listener must be detached while its invocation is still draining.
  bool reachedDrain = draining.try_acquire_for(30s);
  HALSIM_SetJoystickAxesAvailable(0, 1);

  float seen = -1;
  int uid = HALSIM_RegisterJoystickAxesCallback(
      0,
      [](const char*, void* p, int32_t, const HAL_JoystickAxes* axes) {
        *static_cast<float*>(p) = axes->axes[0];
      },
      &seen, true);
  float initial = seen;
  state.gate.release.release();
  writer.join();
  reset.join();
  CHECK(reachedDrain);
  CHECK(waited);
  CHECK(completedOnReturn);
  CHECK_FALSE(state.notified);
  CHECK(initial == 0);
  HALSIM_SetJoystickAxis(0, 0, 0.5);
  CHECK(seen == 0.5f);
  HALSIM_CancelJoystickAxesCallback(uid);
  HALSIM_ResetDriverStationData();
}

TEST_CASE("Op mode callbacks retain strings when options are replaced",
          "[hal][simcallbacks]") {
  HAL_OpModeOption option{};
  option.id = 1;
  WPI_InitString(&option.name, "Original");
  WPI_InitString(&option.group, "");
  WPI_InitString(&option.description, "");
  std::string seen;
  int uid = HALSIM_RegisterOpModeOptionsCallback(
      [](const char*, void* p, const HAL_OpModeOption* options, int32_t count) {
        if (count == 1) {
          HAL_SetOpModeOptions(nullptr, 0);
          *static_cast<std::string*>(p) =
              wpi::util::to_string_view(&options[0].name);
        }
      },
      &seen, false);
  int status = HAL_SetOpModeOptions(&option, 1);
  HALSIM_CancelOpModeOptionsCallback(uid);
  HAL_SetOpModeOptions(nullptr, 0);
  CHECK(status == 0);
  CHECK(seen == "Original");
}

TEST_CASE(
    "Callbacks see both updated solenoids without holding the module lock",
    "[hal][simcallbacks]") {
  int32_t status = 0;
  HALSIM_ResetCTREPCMData(1);
  auto pcm = HAL_InitializeCTREPCM(0, 1, nullptr, &status);
  REQUIRE(status == 0);
  struct State {
    HAL_CTREPCMHandle pcm;
    int32_t value = 0;
    int32_t status = 0;
  } state{pcm};
  auto uid = HALSIM_RegisterCTREPCMSolenoidOutputCallback(
      1, 0,
      [](const char*, void* param, const HAL_Value*) {
        auto& state = *static_cast<State*>(param);
        state.value = HAL_GetCTREPCMSolenoids(state.pcm, &state.status);
      },
      &state, false);
  HAL_SetCTREPCMSolenoids(pcm, 3, 3, &status);
  HALSIM_CancelCTREPCMSolenoidOutputCallback(1, 0, uid);
  HAL_FreeCTREPCM(pcm);
  HALSIM_ResetCTREPCMData(1);
  CHECK(status == 0);
  CHECK(state.status == 0);
  CHECK(state.value == 3);
}
}  // namespace
