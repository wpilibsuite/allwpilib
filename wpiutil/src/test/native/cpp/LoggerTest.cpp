// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/Logger.hpp"

#include <memory>
#include <mutex>
#include <semaphore>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace wpi::util;

TEST_CASE("Logger callback can replace itself", "[Logger]") {
  Logger logger;
  auto token = std::make_shared<int>();
  std::weak_ptr<int> lifetime = token;
  std::vector<std::string> messages;
  auto replace = [&] {
    logger.SetLogger(
        [&](auto, auto, auto, const char* msg) { messages.emplace_back(msg); });
    CHECK_FALSE(lifetime.expired());
  };
  logger.SetLogger([&, token = std::move(token), count = 0](
                       auto, auto, auto, const char* msg) mutable {
    messages.emplace_back(msg);
    if (++count == 2) {
      replace();
    }
  });

  logger.DoLog(WPI_LOG_INFO, __FILE__, __LINE__, "first");
  WPI_INFO(logger, "second {}", 2);
  CHECK(lifetime.expired());
  WPI_INFO(logger, "third");
  CHECK(messages == std::vector<std::string>{"first", "second 2", "third"});
}

TEST_CASE("Logger retains an active callback while clearing it", "[Logger]") {
  std::binary_semaphore started{0};
  std::binary_semaphore resume{0};
  auto token = std::make_shared<int>();
  std::weak_ptr<int> lifetime = token;
  Logger logger{[&, token = std::move(token)](auto...) {
    started.release();
    resume.acquire();
  }};
  std::thread worker{
      [&] { logger.DoLog(WPI_LOG_INFO, __FILE__, __LINE__, "message"); }};
  started.acquire();
  logger.SetLogger(nullptr);
  bool retained = !lifetime.expired();
  resume.release();
  worker.join();
  CHECK(retained);
  CHECK(lifetime.expired());
  CHECK_FALSE(logger.HasLogger());
}

TEST_CASE("Logger copies share callback state and keep independent levels",
          "[Logger]") {
  std::vector<int> calls;
  Logger logger{[&, count = 0](auto...) mutable { calls.push_back(++count); },
                WPI_LOG_WARNING};
  WPI_WARNING(logger, "first");
  Logger copy = logger;
  Logger assigned;
  assigned = logger;
  logger.set_min_level(WPI_LOG_INFO);
  WPI_INFO(logger, "second");
  WPI_INFO(copy, "filtered");
  WPI_INFO(assigned, "filtered");
  Logger moved;
  moved = std::move(copy);
  CHECK(moved.min_level() == WPI_LOG_WARNING);
  CHECK_FALSE(copy.HasLogger());
  CHECK(assigned.min_level() == WPI_LOG_WARNING);
  WPI_WARNING(moved, "third");
  WPI_WARNING(assigned, "fourth");
  CHECK(calls == std::vector<int>{1, 2, 3, 4});
}

TEST_CASE("Logger copies keep independent callback replacements", "[Logger]") {
  std::vector<int> calls;
  auto token = std::make_shared<int>();
  std::weak_ptr<int> lifetime = token;
  Logger logger{[&, token = std::move(token), count = 0](auto...) mutable {
    calls.push_back(++count);
  }};
  Logger copy = logger;
  Logger assigned;
  assigned = logger;
  logger.SetLogger([&](auto...) { calls.push_back(100); });
  CHECK_FALSE(lifetime.expired());
  WPI_INFO(logger, "replacement");
  WPI_INFO(copy, "original callback");
  copy.SetLogger(nullptr);
  WPI_INFO(copy, "disabled");
  WPI_INFO(assigned, "original callback again");
  WPI_INFO(logger, "replacement again");
  CHECK(calls == std::vector<int>{100, 1, 2, 100});
  CHECK_FALSE(lifetime.expired());
  assigned.SetLogger(nullptr);
  CHECK(lifetime.expired());
}

TEST_CASE("Logger copies share state during concurrent logging", "[Logger]") {
  constexpr int NUM_MESSAGES = 1000;
  std::binary_semaphore started{0};
  std::mutex mutex;
  int calls = 0;
  Logger logger{[&, count = 0](auto...) mutable {
    std::scoped_lock lock{mutex};
    calls = ++count;
  }};
  std::thread worker{[&] {
    started.release();
    for (int i = 0; i < NUM_MESSAGES; ++i) {
      logger.DoLog(WPI_LOG_INFO, __FILE__, __LINE__, "original");
    }
  }};
  started.acquire();
  for (int i = 0; i < NUM_MESSAGES; ++i) {
    Logger copy = logger;
    Logger assigned;
    assigned = logger;
    copy.DoLog(WPI_LOG_INFO, __FILE__, __LINE__, "copy constructed");
    WPI_INFO(assigned, "copy assigned");
  }
  worker.join();
  CHECK(calls == 3 * NUM_MESSAGES);
}
