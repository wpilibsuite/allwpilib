// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/Synchronization.hpp"

#include <chrono>
#include <cstdint>
#include <future>
#include <mutex>
#include <semaphore>
#include <span>
#include <thread>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include "wpi/util/condition_variable.hpp"
#include "wpi/util/function_ref.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi::util::impl {
std::span<WPI_Handle> WaitForObjects(
    std::span<const WPI_Handle> handles, std::span<WPI_Handle> signaled,
    bool* timedOut,
    function_ref<std::cv_status(condition_variable&, std::unique_lock<mutex>&)>
        wait);
}  // namespace wpi::util::impl

TEST_CASE("EventTest AutoReset", "[wpiutil]") {
  auto event = wpi::util::MakeEvent(false, false);
  std::thread thr([&] { wpi::util::SetEvent(event); });
  wpi::util::WaitForObject(event);
  thr.join();
  bool timedOut;
  wpi::util::WaitForObject(event, 0, &timedOut);
  REQUIRE(timedOut == true);
}

TEST_CASE("EventTest ManualReset", "[wpiutil]") {
  auto event = wpi::util::MakeEvent(true, false);
  int done = 0;
  std::thread thr([&] {
    wpi::util::SetEvent(event);
    ++done;
  });
  wpi::util::WaitForObject(event);
  thr.join();
  REQUIRE(done == 1);
  bool timedOut;
  wpi::util::WaitForObject(event, 0, &timedOut);
  REQUIRE(timedOut == false);
}

TEST_CASE("EventTest InitialSet", "[wpiutil]") {
  auto event = wpi::util::MakeEvent(false, true);
  bool timedOut;
  wpi::util::WaitForObject(event, 0, &timedOut);
  REQUIRE(timedOut == false);
}

TEST_CASE("EventTest DestroyWakesAllWaiters", "[wpiutil]") {
  using namespace std::chrono_literals;

  auto event = wpi::util::MakeEvent();
  std::counting_semaphore<2> registrations{0};
  auto wait = [&] {
    WPI_Handle handles[] = {event};
    WPI_Handle signaled[1];
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    bool registered = false;
    bool timedOut;
    auto result = wpi::util::impl::WaitForObjects(
        handles, signaled, &timedOut, [&](auto& cv, auto& lock) {
          // Count each waiter once, even if it wakes spuriously. DestroyEvent
          // cannot take the manager lock until wait_until releases it.
          if (!registered) {
            registered = true;
            registrations.release();
          }
          return cv.wait_until(lock, deadline);
        });
    return !timedOut && result.size() == 1 && result[0] == (event | INT32_MIN);
  };
  auto first = std::async(std::launch::async, wait);
  auto second = std::async(std::launch::async, wait);
  CHECK(registrations.try_acquire_for(2s));
  CHECK(registrations.try_acquire_for(2s));
  wpi::util::DestroyEvent(event);
  CHECK(first.get());
  CHECK(second.get());

  // Unregistering a waiter must leave the destroyed handle invalid.
  bool timedOut;
  CHECK_FALSE(wpi::util::WaitForObject(event, 0, &timedOut));
  CHECK_FALSE(timedOut);
}

TEST_CASE("SignalObjectTest ReusedHandlePreservesNewSignal", "[wpiutil]") {
  constexpr WPI_Handle SIGNAL_HANDLE = wpi::util::HANDLE_TYPE_USER_BASE << 24;
  wpi::util::SignalObject<WPI_Handle> signal{SIGNAL_HANDLE};
  WPI_Handle handles[] = {signal.GetHandle()};
  WPI_Handle signaled[1];
  bool reused = false;
  bool timedOut;
  auto result = wpi::util::impl::WaitForObjects(
      handles, signaled, &timedOut, [&](auto&, auto& lock) {
        if (reused) {
          return std::cv_status::timeout;
        }
        // Reuse the handle before the original waiter reacquires the lock.
        lock.unlock();
        wpi::util::DestroySignalObject(SIGNAL_HANDLE);
        wpi::util::CreateSignalObject(SIGNAL_HANDLE, false, true);
        reused = true;
        lock.lock();
        return std::cv_status::no_timeout;
      });
  REQUIRE(reused);
  CHECK_FALSE(timedOut);
  REQUIRE(result.size() == 1u);
  CHECK(result[0] == (SIGNAL_HANDLE | INT32_MIN));

  // Only a new waiter can consume the replacement's auto-reset signal.
  CHECK(wpi::util::WaitForObject(SIGNAL_HANDLE, 0, &timedOut));
  CHECK_FALSE(timedOut);
  CHECK_FALSE(wpi::util::WaitForObject(SIGNAL_HANDLE, 0, &timedOut));
  CHECK(timedOut);
}

TEST_CASE("EventTest WaitMultiple", "[wpiutil]") {
  auto event1 = wpi::util::MakeEvent(false, false);
  auto event2 = wpi::util::MakeEvent(false, false);
  std::thread thr([&] { wpi::util::SetEvent(event2); });
  WPI_Handle signaled[2];
  auto result1 = wpi::util::WaitForObjects({event1, event2}, signaled);
  thr.join();
  REQUIRE(result1.size() == 1u);
  REQUIRE(result1[0] == event2);
  bool timedOut;
  auto result2 =
      wpi::util::WaitForObjects({event1, event2}, signaled, 0, &timedOut);
  REQUIRE(timedOut == true);
  REQUIRE(result2.size() == 0u);
}
