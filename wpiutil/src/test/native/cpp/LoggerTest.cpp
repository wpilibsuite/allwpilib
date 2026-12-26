// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/Logger.hpp"

#include <memory>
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

TEST_CASE("Logger copies preserve independent callback state and levels",
          "[Logger]") {
  std::vector<int> calls;
  Logger logger{[&, count = 0](auto...) mutable { calls.push_back(++count); },
                WPI_LOG_WARNING};
  WPI_WARNING(logger, "first");
  Logger copy = logger;
  logger.set_min_level(WPI_LOG_INFO);
  WPI_INFO(logger, "second");
  WPI_INFO(copy, "filtered");
  Logger moved;
  moved = std::move(copy);
  CHECK(moved.min_level() == WPI_LOG_WARNING);
  WPI_WARNING(moved, "second on copy");
  CHECK(calls == std::vector<int>{1, 2, 2});
}
