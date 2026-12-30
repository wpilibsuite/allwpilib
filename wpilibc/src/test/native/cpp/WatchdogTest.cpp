// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/system/Watchdog.hpp"

#include <stdint.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <latch>
#include <memory>
#include <optional>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "wpi/hal/HAL.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/simulation/SimHooks.hpp"
#include "wpi/util/string.hpp"

using namespace wpi;

namespace {
class WatchdogTest {
 public:
  WatchdogTest() { wpi::sim::PauseTiming(); }

  ~WatchdogTest() { wpi::sim::ResumeTiming(); }
};

class WatchdogReporter {
 public:
  explicit WatchdogReporter(std::function<void(std::string_view)> report) {
    s_report = std::move(report);
    HALSIM_SetSendError([](HAL_Bool, int32_t, const WPI_String* details,
                           const WPI_String*, const WPI_String*, HAL_Bool) {
      auto message = wpi::util::to_string_view(details);
      if (message.starts_with("Warning: Watchdog not fed within ") ||
          message.starts_with(
              "Error: Unhandled exception in Watchdog callback")) {
        s_report(message);
      }
      return 0;
    });
  }

  ~WatchdogReporter() {
    sim::StepTiming(0_s);
    HALSIM_SetSendError(nullptr);
    s_report = nullptr;
  }

 private:
  static inline std::function<void(std::string_view)> s_report;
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

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest QueueUpdatesDuringReporting",
                 "[wpilibc]") {
  sim::StepTiming(1.1_s);
  std::binary_semaphore reporting{0};
  std::binary_semaphore release{0};
  bool timedOut = false;
  WatchdogReporter reporter{[&](std::string_view) {
    reporting.release();
    timedOut = !release.try_acquire_for(std::chrono::seconds{5});
  }};

  std::atomic<int> calls{0};
  Watchdog watchdog{0.1_s, [&] { ++calls; }};
  watchdog.Enable();
  sim::StepTimingAsync(0.1_s);
  REQUIRE(reporting.try_acquire_for(std::chrono::seconds{5}));
  CHECK(calls.load() == 1);
  watchdog.Disable();
  CHECK(watchdog.IsExpired());
  Watchdog moved{std::move(watchdog)};
  moved.SetTimeout(0.2_s);
  CHECK_FALSE(moved.IsExpired());
  release.release();
  sim::StepTiming(0_s);
  CHECK_FALSE(timedOut);
  sim::StepTiming(0.2_s);
  CHECK(calls.load() == 2);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest TimeoutSnapshotAndSuppression",
                 "[wpilibc]") {
  sim::StepTiming(1.1_s);
  std::vector<std::string> reports;
  WatchdogReporter reporter{
      [&](std::string_view msg) { reports.emplace_back(msg); }};

  int calls = 0;
  Watchdog watchdog(0.1_s, [&] {
    if (++calls == 1) {
      watchdog.SetTimeout(0.2_s);
    }
  });
  watchdog.Enable();
  sim::StepTiming(0.1_s);
  sim::StepTiming(0.2_s);  // Rate limited
  watchdog.SuppressTimeoutMessage(true);
  watchdog.SetTimeout(1.2_s);
  sim::StepTiming(1.2_s);
  watchdog.SuppressTimeoutMessage(false);
  watchdog.SetTimeout(1.3_s);
  sim::StepTiming(1.3_s);
  CHECK(calls == 4);
  REQUIRE(reports.size() == 2);
  CHECK(reports[0].ends_with("Watchdog not fed within 0.100000s"));
  CHECK(reports[1].ends_with("Watchdog not fed within 1.300000s"));
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest CallbackFailure", "[wpilibc]") {
  sim::StepTiming(1.1_s);
  std::vector<std::string> reports;
  WatchdogReporter reporter{[&](std::string_view message) {
    reports.emplace_back(message);
    if (message.starts_with("Error: ")) {
      // Failure to report the exception must not skip the timeout warning.
      throw std::runtime_error{"test reporting failure"};
    }
  }};

  Watchdog first{0.1_s,
                 [] { throw std::runtime_error{"test callback failure"}; }};
  Watchdog second{0.2_s, [] { throw 42; }};
  second.SuppressTimeoutMessage(true);
  bool fired = false;
  Watchdog third{0.3_s, [&] { fired = true; }};
  third.SuppressTimeoutMessage(true);
  first.Enable();
  second.Enable();
  third.Enable();
  sim::StepTiming(0.3_s);

  CHECK(first.IsExpired());
  CHECK(second.IsExpired());
  CHECK(fired);
  REQUIRE(reports.size() == 3);
  CHECK(reports[0].ends_with("test callback failure"));
  CHECK(reports[1].ends_with("Watchdog not fed within 0.100000s"));
  CHECK(reports[2].starts_with(
      "Error: Unhandled exception in Watchdog callback"));
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest ReportingFailure", "[wpilibc]") {
  sim::StepTiming(1.1_s);
  bool attempted = false;
  WatchdogReporter reporter{[&](std::string_view) {
    attempted = true;
    throw std::runtime_error{"test reporting failure"};
  }};

  int calls = 0;
  Watchdog first{0.1_s, [&] { ++calls; }};
  Watchdog second{0.2_s, [&] { ++calls; }};
  second.SuppressTimeoutMessage(true);
  first.Enable();
  second.Enable();
  sim::StepTiming(0.2_s);
  CHECK(attempted);
  CHECK(calls == 2);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest WaitsForRunningCallback",
                 "[wpilibc]") {
  std::latch started{1};
  std::atomic<bool> finished = false;

  auto watchdog = std::make_unique<Watchdog>(0.2_s, [&] {
    started.count_down();
    // Give the main thread time to incorrectly return early
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    finished = true;
  });
  Watchdog other{0.2_s, [] {}};

  // Start the callback, but don't wait for it to finish like StepTiming() would
  watchdog->Enable();
  wpi::sim::StepTimingAsync(0.2_s);
  started.wait();

  // Each of these must block until the callback finishes
  SECTION("Destroy") {
    watchdog.reset();
  }
  SECTION("Move from") {
    other = std::move(*watchdog);
  }
  SECTION("Move to") {
    *watchdog = std::move(other);
  }

  CHECK(finished);
  // The callback has finished. Wait for its warning and notifier acknowledgment
  // before the next section calls StepTimingAsync().
  sim::StepTiming(0_s);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest WaitsAfterMoveInCallback",
                 "[wpilibc]") {
  std::binary_semaphore moved{0};
  std::binary_semaphore returned{0};
  bool returnedEarly = false;
  std::unique_ptr<Watchdog> destination;
  Watchdog source(0.2_s, [&] {
    destination = std::make_unique<Watchdog>(std::move(source));
    moved.release();
    returnedEarly = returned.try_acquire_for(std::chrono::milliseconds{100});
  });
  Watchdog other{1_s, [] {}};
  source.SuppressTimeoutMessage(true);
  source.Enable();
  sim::StepTimingAsync(0.2_s);
  REQUIRE(moved.try_acquire_for(std::chrono::seconds{5}));

  // The callback is now owned by destination and is still running.
  SECTION("Destroy") {
    destination.reset();
  }
  SECTION("Move from") {
    other = std::move(*destination);
  }
  SECTION("Move to") {
    *destination = std::move(other);
  }
  returned.release();
  sim::StepTiming(0_s);
  CHECK_FALSE(returnedEarly);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest ReusesStorageInCallback",
                 "[wpilibc]") {
  bool reconstruct = false;
  SECTION("Reconstruct") {
    reconstruct = true;
  }
  SECTION("Replace") {}

  std::binary_semaphore moved{0};
  std::binary_semaphore destroyed{0};
  bool blocked = false;
  std::optional<Watchdog> watchdog;
  std::optional<Watchdog> destination;
  watchdog.emplace(0.2_s, [&] {
    // Both paths replace the running watchdog at the same address.
    if (reconstruct) {
      watchdog.emplace(1_s, [] {});
    } else {
      *watchdog = Watchdog{1_s, [] {}};
    }
    destination.emplace(std::move(*watchdog));
    moved.release();
    blocked = !destroyed.try_acquire_for(std::chrono::milliseconds{100});
  });
  watchdog->SuppressTimeoutMessage(true);
  watchdog->Enable();
  sim::StepTimingAsync(0.2_s);
  REQUIRE(moved.try_acquire_for(std::chrono::seconds{5}));

  // This watchdog owns a different callback, so destroying it must not wait
  // for the original callback to finish.
  destination.reset();
  destroyed.release();
  sim::StepTiming(0_s);
  CHECK_FALSE(blocked);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest DestroyInCallback", "[wpilibc]") {
  Watchdog other{1_s, [] {}};
  other.Enable();
  std::binary_semaphore stepReturned{0};
  bool returnedEarly = false;
  auto destroyed = std::make_shared<std::binary_semaphore>(0);
  struct CallbackState {
    Watchdog& other;
    std::binary_semaphore& stepReturned;
    bool& returnedEarly;
    std::shared_ptr<std::binary_semaphore> destroyed;
    ~CallbackState() {
      other.Disable();
      // StepTiming must wait for the callback's captures to be released.
      returnedEarly =
          stepReturned.try_acquire_for(std::chrono::milliseconds{50});
      destroyed->release();
    }
  };
  std::unique_ptr<Watchdog> watchdog;
  auto state = std::make_shared<CallbackState>(other, stepReturned,
                                               returnedEarly, destroyed);
  std::weak_ptr<CallbackState> lifetime = state;
  bool aliveDuringCallback = false;
  watchdog = std::make_unique<Watchdog>(
      0.4_s,
      [state = std::move(state), &watchdog, &lifetime, &aliveDuringCallback] {
        auto& owner = watchdog;
        auto& observedLifetime = lifetime;
        auto& observedAlive = aliveDuringCallback;
        owner.reset();
        observedAlive = !observedLifetime.expired();
      });
  watchdog->SuppressTimeoutMessage(true);
  watchdog->Enable();
  sim::StepTiming(0.4_s);
  stepReturned.release();
  REQUIRE(destroyed->try_acquire_for(std::chrono::seconds{5}));

  CHECK_FALSE(returnedEarly);
  CHECK_FALSE(watchdog);
  CHECK(aliveDuringCallback);
  CHECK(lifetime.expired());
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
  std::latch started{1};
  uint32_t watchdogCounter = 0;

  Watchdog watchdog1(0.2_s, [] {});
  Watchdog watchdog2(0.2_s, [&] {
    if (++watchdogCounter == 1) {
      started.count_down();
      // Give the main thread time to start the move
      std::this_thread::sleep_for(std::chrono::milliseconds{100});
      watchdog1.Enable();
      watchdog2.Enable();
    }
  });

  watchdog2.Enable();
  wpi::sim::StepTimingAsync(0.2_s);
  started.wait();
  // Try to move while the callback is running.
  watchdog1 = std::move(watchdog2);

  // The moved watchdog must only be queued once
  wpi::sim::StepTiming(1_s);
  CHECK(2u == watchdogCounter);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest MoveAssignmentReleasesCallback",
                 "[wpilibc]") {
  bool called = false;
  auto other = std::make_shared<Watchdog>(1_s, [] {});
  other->Enable();
  std::weak_ptr<Watchdog> lifetime = other;
  Watchdog destination{1_s, [other = std::move(other)] { other->Disable(); }};
  Watchdog source{0.4_s, [&] { called = true; }};
  source.SuppressTimeoutMessage(true);
  source.Enable();

  // Destroying the old callback destroys its captured watchdog, which takes
  // the same mutex in its destructor.
  destination = std::move(source);
  CHECK(lifetime.expired());
  sim::StepTiming(0.4_s);
  CHECK(destination.IsExpired());
  CHECK(called);
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest MutableCallbackState",
                 "[wpilibc]") {
  int observed = 0;
  Watchdog watchdog{0.4_s,
                    [count = 0, &observed]() mutable { observed = ++count; }};
  watchdog.SuppressTimeoutMessage(true);

  for (int i = 1; i <= 3; ++i) {
    watchdog.Enable();
    sim::StepTiming(0.4_s);
    CHECK(observed == i);
  }
}

TEST_CASE_METHOD(WatchdogTest, "WatchdogTest DisableWithPendingAlarm",
                 "[wpilibc]") {
  std::atomic<int> calls{0};
  Watchdog other{1_s, [] {}};
  Watchdog watchdog{0.2_s, [&] { ++calls; }};
  watchdog.SuppressTimeoutMessage(true);

  // Race the scheduler for the queue lock after signaling the shared notifier.
  for (int i = 1; i <= 50; ++i) {
    other.Enable();
    watchdog.Enable();
    sim::StepTimingAsync(0.2_s);
    other.Disable();
    // Wait for the pending alarm without triggering a replacement alarm.
    sim::StepTiming(0_s);
    REQUIRE(calls.load() == i);
  }
}
