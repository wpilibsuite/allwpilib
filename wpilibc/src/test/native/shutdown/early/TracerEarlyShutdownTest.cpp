// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <semaphore>
#include <string_view>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/DriverStation.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/system/Tracer.hpp"

namespace wpi::util::impl {
void SetSafeThreadNotifiers(void* (*onStart)(), void (*onEnd)(void*));
}  // namespace wpi::util::impl

namespace {
std::binary_semaphore firstReport{0};
std::binary_semaphore releaseReport{0};
std::atomic_bool reportingStarted{false};
std::atomic_bool reporterStopped{false};
thread_local bool isEpochReporter = false;

void CheckReporterStopped() {
  if (reportingStarted && !reporterStopped) {
    std::abort();
  }
}
}  // namespace

TEST_CASE("TracerEarlyShutdownTest ActiveAndPendingReports", "[wpilibc]") {
  wpi::util::impl::SetSafeThreadNotifiers(nullptr, [](void*) {
    if (isEpochReporter) {
      reporterStopped = true;
    }
  });
  wpi::Tracer tracer;
#ifndef _WIN32
  // On Unix, this runs after backend destruction but before owner destruction.
  // Windows DLL backends outlive the executable's owner, checked in main().
  REQUIRE(std::atexit(CheckReporterStopped) == 0);
#endif
  REQUIRE(HAL_Initialize());
  // Release the active report before backend teardown starts. Shutdown must
  // finish that report and stop the worker before destroying the backend.
  REQUIRE(std::atexit([] { releaseReport.release(); }) == 0);
  HALSIM_PauseTiming();
  HALSIM_StepTiming(1'100'000'000);
  HAL_SetPrintErrorImpl([](const WPI_String* line) {
    if (!std::string_view{line->str, line->len}.contains("\tEarlyTracer")) {
      return;
    }
    isEpochReporter = true;
    if (!reportingStarted.exchange(true)) {
      firstReport.release();
      if (!releaseReport.try_acquire_for(std::chrono::seconds{5})) {
        std::abort();
      }
    }
  });
  tracer.AddEpoch("EarlyTracerActive");
  tracer.PrintEpochs();
  REQUIRE(firstReport.try_acquire_for(std::chrono::seconds{5}));
  tracer.ClearEpochs();
  HALSIM_StepTiming(1'100'000'000);
  tracer.AddEpoch("EarlyTracerPending");
  tracer.PrintEpochs();
}

int main(int argc, char** argv) {
  std::atexit(CheckReporterStopped);
  return Catch::Session().run(argc, argv);
}
