// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <semaphore>
#include <string>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/DriverStation.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/system/Tracer.hpp"

namespace {
constexpr int NUM_REPORTS = 6;
std::counting_semaphore<> printed{0};
std::binary_semaphore releaseReport{0};
std::atomic_int numPrinted{0};
std::atomic_bool finished{false};
}  // namespace

TEST_CASE("TracerShutdownTest ActiveReportAndLateHalShutdown", "[wpilibc]") {
  REQUIRE(HAL_Initialize());
  HALSIM_PauseTiming();
  HALSIM_StepTiming(1'100'000'000);
  wpi::Tracer tracer;

  // Run before the reporter's destructor, but after any HAL state lazily
  // initialized by the first report. This exposes incorrect destruction order.
  REQUIRE(std::atexit([] { releaseReport.release(); }) == 0);
  HAL_SetPrintErrorImpl([](const WPI_String*) {
    auto count = ++numPrinted;
    printed.release();
    if (count == NUM_REPORTS) {
      if (!releaseReport.try_acquire_for(std::chrono::seconds{5})) {
        std::abort();
      }
      finished = true;
    }
  });

  // Fill HAL's five cached messages with heap-allocated strings. Replacing a
  // cached message after it is destroyed must fail under AddressSanitizer.
  for (int i = 0; i < NUM_REPORTS; ++i) {
    tracer.ClearEpochs();
    tracer.AddEpoch(std::string(200, 'A' + i));
    tracer.PrintEpochs();
    REQUIRE(printed.try_acquire_for(std::chrono::seconds{5}));
    HALSIM_StepTiming(1'100'000'000);
  }
  // Return with the last report blocked and let normal process exit join it.
}

int main(int argc, char** argv) {
  // Register before HAL_Initialize(), so this runs after the lazily created
  // shutdown registry has been destroyed.
  if (std::atexit(HAL_Shutdown) != 0) {
    return 1;
  }
  // The reporter is linked into this executable so CRT cleanup joins its
  // worker before terminating the other threads.
  // Check after the reporter is destroyed. List-only invocations send nothing.
  std::atexit([] {
    if (numPrinted != 0 && !finished) {
      std::abort();
    }
  });
  return Catch::Session().run(argc, argv);
}
