// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/HAL.h"

#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/DriverStation.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/Notifier.h"
#include "wpi/hal/Power.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/util/Handle.hpp"
#include "wpi/util/scope"

namespace wpi::hal {
TEST_CASE("HALTest RuntimeType", "[hal]") {
  CHECK(HAL_RuntimeType::HAL_RUNTIME_SIMULATION == HAL_GetRuntimeType());
}

TEST_CASE("HALTest ProgramStartRequiresNewAlarm", "[hal]") {
  auto started = HALSIM_GetProgramStarted();
  auto paused = HALSIM_IsTimingPaused();
  HALSIM_PauseTiming();
  HALSIM_SetProgramStarted(false);
  wpi::util::scope_exit restore{[=] {
    HALSIM_SetProgramStarted(started);
    if (!paused) {
      HALSIM_ResumeTiming();
    }
  }};

  int32_t status = 0;
  wpi::util::Handle<HAL_NotifierHandle, HAL_DestroyNotifier> notifier{
      HAL_CreateNotifier(&status)};
  REQUIRE(status == HAL_SUCCESS);
  HAL_SetNotifierAlarm(notifier, 1000, 0, false, true, &status);
  REQUIRE(status == HAL_SUCCESS);
  CHECK_FALSE(HALSIM_IsProgramStartReady(false));

  HALSIM_SetProgramStarted(true);
  CHECK(HALSIM_IsProgramStartReady(false));
  CHECK_FALSE(HALSIM_IsProgramStartReady(true));

  // Even rearming the same alarm at the same timestamp counts as a new set.
  HAL_SetNotifierAlarm(notifier, 1000, 0, false, true, &status);
  REQUIRE(status == HAL_SUCCESS);
  CHECK(HALSIM_IsProgramStartReady(true));
  HALSIM_SetProgramStarted(false);
  CHECK_FALSE(HALSIM_IsProgramStartReady(true));
}

TEST_CASE("HALTest CppSendErrorUnwindsHandlerException", "[hal]") {
  struct ResetHandler {
    ~ResetHandler() {
      HALSIM_SetSendError(nullptr);
      HAL_SetPrintErrorImpl(nullptr);
    }
  } resetHandler;
  HALSIM_SetSendError(nullptr);
  HAL_SetPrintErrorImpl(nullptr);
  SECTION("SimulationHandler") {
    HALSIM_SetSendError([](HAL_Bool, int32_t, const WPI_String*,
                           const WPI_String*, const WPI_String*,
                           HAL_Bool) -> int32_t {
      throw std::runtime_error{"test reporting failure"};
    });
  }
  SECTION("ConsoleHandler") {
    HAL_SetPrintErrorImpl([](const WPI_String*) {
      throw std::runtime_error{"test reporting failure"};
    });
  }
  int cleanups = 0;
  struct Cleanup {
    int& count;
    std::string data = std::string(256, 'x');
    ~Cleanup() { ++count; }
  };
  auto report = [&] {
    Cleanup cleanup{cleanups};
    SendError(false, 1, "handler exception", "", "", true);
  };
  CHECK_THROWS_AS(report(), std::runtime_error);
  REQUIRE(cleanups == 1);
  HALSIM_SetSendError(nullptr);
  HAL_SetPrintErrorImpl(nullptr);
  CHECK_NOTHROW(SendError(false, 1, "handler recovered", "", "", true));
}

TEST_CASE("HALTest SystemcoreGettersClearStatus", "[hal]") {
  // Each getter should report success even if status holds an earlier error.
  auto check = [](auto getter) {
    int32_t status = HAL_PARAMETER_OUT_OF_RANGE;
    getter(&status);
    CHECK(status == HAL_SUCCESS);
  };
  check(HAL_GetSystemActive);
  check(HAL_GetBrownedOut);
  check(HAL_GetCommsDisableCount);
  check(HAL_GetBrownoutCount);
  check(HAL_GetCPUUtilization);
  check(HAL_GetRAMAvailable);
  check(HAL_GetStorageAvailable);
  check(HAL_GetVinVoltage);
  check(HAL_GetUserCurrent3V3);
  check(HAL_GetUserActive3V3);
  check(HAL_GetUserCurrentFaults3V3);
  check(HAL_GetCPUTemp);
}

TEST_CASE("HALTest ShutdownCallbacks", "[hal]") {
  std::vector<int> calls;
  HAL_OnShutdown(&calls, [](void* param) {
    static_cast<std::vector<int>*>(param)->push_back(1);
  });
  HAL_OnShutdown(&calls, [](void* param) {
    static_cast<std::vector<int>*>(param)->push_back(2);
  });

  HAL_Shutdown();
  CHECK(calls == (std::vector<int>{2, 1}));
  HAL_Shutdown();
  CHECK(calls == (std::vector<int>{2, 1}));
}

TEST_CASE("HALTest ShutdownCallbackRegistrationDuringShutdown", "[hal]") {
  int calls = 0;
  HAL_OnShutdown(&calls, [](void* param) {
    ++*static_cast<int*>(param);
    HAL_OnShutdown(param, [](void* param) { ++*static_cast<int*>(param); });
  });

  HAL_Shutdown();
  CHECK(calls == 1);
  HAL_Shutdown();
  CHECK(calls == 2);
  HAL_Shutdown();
  CHECK(calls == 2);
}
}  // namespace wpi::hal
