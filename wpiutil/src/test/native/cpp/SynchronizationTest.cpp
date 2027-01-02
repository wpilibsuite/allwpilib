// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/Synchronization.hpp"

#include <chrono>
#include <future>
#include <latch>
#include <thread>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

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
  std::latch started{2};
  auto wait = [&] {
    started.count_down();
    bool timedOut;
    bool signaled = wpi::util::WaitForObject(event, 2.0, &timedOut);
    return !signaled && !timedOut;
  };
  auto first = std::async(std::launch::async, wait);
  auto second = std::async(std::launch::async, wait);
  started.wait();
  CHECK(first.wait_for(10ms) == std::future_status::timeout);
  CHECK(second.wait_for(0ms) == std::future_status::timeout);
  wpi::util::DestroyEvent(event);
  CHECK(first.get());
  CHECK(second.get());

  // Unregistering a waiter must leave the destroyed handle invalid.
  bool timedOut;
  CHECK_FALSE(wpi::util::WaitForObject(event, 0, &timedOut));
  CHECK_FALSE(timedOut);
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
