// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/system/Watchdog.hpp"

#include <stdint.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <latch>
#include <memory>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "wpi/hal/HAL.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/simulation/SimHooks.hpp"

using namespace wpi;

namespace {
class WatchdogTest {
 public:
  WatchdogTest() { wpi::sim::PauseTiming(); }

  ~WatchdogTest() { wpi::sim::ResumeTiming(); }
};

// Steps the paused clock to an odd nanosecond count of at least 2^53. Seconds
// in a double can't represent it, so it catches rounding from converting
// timestamps through seconds.
void StepToLargeClock() {
  int64_t now = HAL_GetMonotonicTime();
  int64_t target = std::max<int64_t>(now, int64_t{1} << 53) | 1;
  HALSIM_StepTiming(target - now);
}

}  // namespace

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest EnableDisable", "[wpilibc]") {
  uint32_t watchdogCounter = 0;

  Watchdog watchdog(0.4_s, [&] { watchdogCounter++; });

  // Run 1
  watchdog.Enable();
  wpi::sim::StepTiming(0.2_s);
  watchdog.Disable();

  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter);

  // Run 2
  watchdogCounter = 0;
  watchdog.Enable();
  wpi::sim::StepTiming(0.4_s);
  watchdog.Disable();

  UNSCOPED_INFO("Watchdog either didn't trigger or triggered more than once");
  CHECK(1u == watchdogCounter);

  // Run 3
  watchdogCounter = 0;
  watchdog.Enable();
  wpi::sim::StepTiming(1_s);
  watchdog.Disable();

  UNSCOPED_INFO("Watchdog either didn't trigger or triggered more than once");
  CHECK(1u == watchdogCounter);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest LargeClock", "[wpilibc]") {
  StepToLargeClock();

  uint32_t watchdogCounter = 0;
  Watchdog watchdog(0.4_s, [&] { watchdogCounter++; });

  watchdog.Enable();
  HALSIM_StepTiming(399'999'999);
  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter);
  HALSIM_StepTiming(1);
  UNSCOPED_INFO("Watchdog didn't trigger at the timeout");
  CHECK(1u == watchdogCounter);

  watchdogCounter = 0;
  watchdog.SetTimeout(0.4_s);
  HALSIM_StepTiming(200'000'000);
  CHECK_THAT(watchdog.GetTime().value(),
             Catch::Matchers::WithinAbs(0.2, 1e-10));
  HALSIM_StepTiming(199'999'999);
  UNSCOPED_INFO("Watchdog triggered early after SetTimeout");
  CHECK(0u == watchdogCounter);
  HALSIM_StepTiming(1);
  UNSCOPED_INFO("Watchdog didn't trigger at the timeout after SetTimeout");
  CHECK(1u == watchdogCounter);

  watchdog.Disable();
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest Reset", "[wpilibc]") {
  uint32_t watchdogCounter = 0;

  Watchdog watchdog(0.4_s, [&] { watchdogCounter++; });

  watchdog.Enable();
  wpi::sim::StepTiming(0.2_s);
  watchdog.Reset();
  wpi::sim::StepTiming(0.2_s);
  watchdog.Disable();

  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest SetTimeout", "[wpilibc]") {
  uint32_t watchdogCounter = 0;

  Watchdog watchdog(1_s, [&] { watchdogCounter++; });

  watchdog.Enable();
  wpi::sim::StepTiming(0.2_s);
  watchdog.SetTimeout(0.2_s);

  CHECK(0.2_s == watchdog.GetTimeout());
  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter);

  wpi::sim::StepTiming(0.3_s);
  watchdog.Disable();

  UNSCOPED_INFO("Watchdog either didn't trigger or triggered more than once");
  CHECK(1u == watchdogCounter);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest IsExpired", "[wpilibc]") {
  Watchdog watchdog(0.2_s, [] {});
  CHECK_FALSE(watchdog.IsExpired());
  watchdog.Enable();

  CHECK_FALSE(watchdog.IsExpired());
  wpi::sim::StepTiming(0.3_s);
  CHECK(watchdog.IsExpired());

  watchdog.Disable();
  CHECK(watchdog.IsExpired());

  watchdog.Reset();
  CHECK_FALSE(watchdog.IsExpired());
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest Epochs", "[wpilibc]") {
  uint32_t watchdogCounter = 0;

  Watchdog watchdog(0.4_s, [&] { watchdogCounter++; });

  // Run 1
  watchdog.Enable();
  watchdog.AddEpoch("Epoch 1");
  wpi::sim::StepTiming(0.1_s);
  watchdog.AddEpoch("Epoch 2");
  wpi::sim::StepTiming(0.1_s);
  watchdog.AddEpoch("Epoch 3");
  watchdog.Disable();

  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter);

  // Run 2
  watchdog.Enable();
  watchdog.AddEpoch("Epoch 1");
  wpi::sim::StepTiming(0.2_s);
  watchdog.Reset();
  wpi::sim::StepTiming(0.2_s);
  watchdog.AddEpoch("Epoch 2");
  watchdog.Disable();

  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest MultiWatchdog", "[wpilibc]") {
  uint32_t watchdogCounter1 = 0;
  uint32_t watchdogCounter2 = 0;

  Watchdog watchdog1(0.2_s, [&] { watchdogCounter1++; });
  Watchdog watchdog2(0.6_s, [&] { watchdogCounter2++; });

  watchdog2.Enable();
  wpi::sim::StepTiming(0.25_s);
  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter1);
  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter2);

  // Sleep enough such that only the watchdog enabled later times out first
  watchdog1.Enable();
  wpi::sim::StepTiming(0.25_s);
  watchdog1.Disable();
  watchdog2.Disable();

  UNSCOPED_INFO("Watchdog either didn't trigger or triggered more than once");
  CHECK(1u == watchdogCounter1);
  UNSCOPED_INFO("Watchdog triggered early");
  CHECK(0u == watchdogCounter2);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest WaitsForRunningCallback",
                 "[wpilibc]") {
  std::latch started{1}, teardown{1}, finish{1};
  std::atomic<bool> finished = false;

  auto watchdog = std::make_unique<Watchdog>(0.2_s, [&] {
    started.count_down();
    finish.wait();
    finished = true;
  });
  Watchdog other{0.2_s, [] {}};

  // Start the callback, but don't wait for it to finish like StepTiming() would
  watchdog->Enable();
  wpi::sim::StepTimingAsync(0.2_s);
  started.wait();

  auto run = [&](auto operation) {
    auto result = std::async(std::launch::async, [&] {
      teardown.count_down();
      operation();
      return finished.load();
    });
    teardown.wait();
    auto status = result.wait_for(std::chrono::milliseconds{10});
    finish.count_down();
    CHECK(status == std::future_status::timeout);
    CHECK(result.get());
  };
  SECTION("Destroy") {
    run([&] { watchdog.reset(); });
  }
  SECTION("Move from") {
    run([&] { other = std::move(*watchdog); });
  }
  SECTION("Move to") {
    run([&] { *watchdog = std::move(other); });
  }

  CHECK(finished);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest DestroyInCallback", "[wpilibc]") {
  std::unique_ptr<Watchdog> watchdog;
  watchdog = std::make_unique<Watchdog>(0.2_s, [&] { watchdog.reset(); });

  watchdog->Enable();
  wpi::sim::StepTiming(0.2_s);

  CHECK_FALSE(watchdog);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest MoveAssign", "[wpilibc]") {
  uint32_t watchdogCounter1 = 0;
  uint32_t watchdogCounter2 = 0;

  Watchdog watchdog1(0.2_s, [&] { watchdogCounter1++; });
  Watchdog watchdog2(0.4_s, [&] { watchdogCounter2++; });

  // Replace an enabled watchdog with one that has a later timeout
  watchdog1.Enable();
  watchdog2.Enable();
  watchdog1 = std::move(watchdog2);
  wpi::sim::StepTiming(0.3_s);
  CHECK(0u == watchdogCounter1);
  CHECK(0u == watchdogCounter2);
  wpi::sim::StepTiming(0.1_s);
  CHECK(1u == watchdogCounter2);

  // An expired watchdog doesn't trigger again after being moved, even once
  // another watchdog updates the alarm
  Watchdog watchdog3{std::move(watchdog1)};
  watchdog2.Enable();
  watchdog2.Disable();
  wpi::sim::StepTiming(1_s);
  CHECK(0u == watchdogCounter1);
  CHECK(1u == watchdogCounter2);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest MoveAssignEnabledByCallback",
                 "[wpilibc]") {
  std::latch started{1}, moving{1}, finish{1};
  uint32_t watchdogCounter = 0;

  Watchdog watchdog1(0.2_s, [] {});
  Watchdog watchdog2(0.2_s, [&] {
    if (++watchdogCounter == 1) {
      started.count_down();
      finish.wait();
      watchdog1.Enable();
      watchdog2.Enable();
    }
  });

  watchdog2.Enable();
  wpi::sim::StepTimingAsync(0.2_s);
  started.wait();
  auto move = std::async(std::launch::async, [&] {
    moving.count_down();
    watchdog1 = std::move(watchdog2);
  });
  moving.wait();
  auto status = move.wait_for(std::chrono::milliseconds{10});
  finish.count_down();
  move.get();
  CHECK(status == std::future_status::timeout);

  // The moved watchdog must only be queued once
  wpi::sim::StepTiming(1_s);
  CHECK(2u == watchdogCounter);
}
