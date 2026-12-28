// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/datalog/FileLogger.hpp"

#include <atomic>
#include <chrono>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>
#endif

TEST_CASE("FileLoggerTest BufferSingleLine", "[datalog][file-logger]") {
  std::vector<std::string> buf;
  auto func = wpi::log::FileLogger::Buffer(
      [&buf](std::string_view line) { buf.emplace_back(line); });
  func("qwertyuiop\n");
  CHECK("qwertyuiop" == buf[0]);
}

TEST_CASE("FileLoggerTest BufferMultiLine", "[datalog][file-logger]") {
  std::vector<std::string> buf;
  auto func = wpi::log::FileLogger::Buffer(
      [&buf](std::string_view line) { buf.emplace_back(line); });
  func("line 1\nline 2\nline 3\n");
  CHECK("line 1\nline 2\nline 3" == buf[0]);
}

TEST_CASE("FileLoggerTest BufferPartials", "[datalog][file-logger]") {
  std::vector<std::string> buf;
  auto func = wpi::log::FileLogger::Buffer(
      [&buf](std::string_view line) { buf.emplace_back(line); });
  func("part 1");
  func("part 2\npart 3");
  CHECK("part 1part 2" == buf[0]);
  func("\n");
  CHECK("part 3" == buf[1]);
}

TEST_CASE("FileLoggerTest BufferMultiplePartials", "[datalog][file-logger]") {
  std::vector<std::string> buf;
  auto func = wpi::log::FileLogger::Buffer(
      [&buf](std::string_view line) { buf.emplace_back(line); });
  func("part 1");
  func("part 2");
  func("part 3");
  func("part 4\n");
  CHECK("part 1part 2part 3part 4" == buf[0]);
}
TEST_CASE("FileLoggerTest BufferMultipleMultiLinePartials",
          "[datalog][file-logger]") {
  std::vector<std::string> buf;
  auto func = wpi::log::FileLogger::Buffer(
      [&buf](std::string_view line) { buf.emplace_back(line); });
  func("part 1");
  func("part 2\npart 3");
  func("part 4\n");
  CHECK("part 1part 2" == buf[0]);
  CHECK("part 3part 4" == buf[1]);
}

#ifdef __linux__
TEST_CASE("FileLoggerTest MissingFileDoesNotDeadlock",
          "[datalog][file-logger]") {
  // Constructing a FileLogger for a nonexistent path used to spawn a reader
  // thread that blocked forever in read() (no watch was ever added, so no
  // event could wake it), and the destructor's join() then deadlocked.
  auto path = std::format("/tmp/wpi_filelogger_missing_{}", getpid());
  unlink(path.c_str());

  // A reader would retain its callback. Check that no reader was launched
  // instead of trying to catch one blocked in read() during destruction.
  auto token = std::make_shared<int>();
  std::weak_ptr<int> reader = token;
  wpi::log::FileLogger logger{path, [token](std::string_view) {}};
  token.reset();
  CHECK(reader.expired());
}

static void CheckDelivery(const std::string& path, std::atomic<bool>& gotData) {
  // The reader seeks to the end asynchronously. Keep appending until it
  // acknowledges a write, with a deadline only to catch a stalled reader.
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
  while (!gotData) {
    REQUIRE(std::chrono::steady_clock::now() < deadline);
    int fd = open(path.c_str(), O_WRONLY | O_APPEND);
    REQUIRE(fd != -1);
    auto written = write(fd, "hello\n", 6);
    close(fd);
    REQUIRE(written == 6);
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
}

TEST_CASE("FileLoggerTest ExistingFileDeliversData", "[datalog][file-logger]") {
  auto path = std::format("/tmp/wpi_filelogger_existing_{}", getpid());
  unlink(path.c_str());
  int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
  REQUIRE(fd != -1);
  close(fd);

  std::atomic<bool> gotData{false};
  {
    wpi::log::FileLogger logger{
        path, [&gotData](std::string_view) { gotData = true; }};

    CheckDelivery(path, gotData);
  }
  unlink(path.c_str());
}

TEST_CASE("FileLoggerTest MoveAssignedLoggerReceivesUpdatesAndStops",
          "[datalog][file-logger]") {
  auto path = std::format("/tmp/wpi_filelogger_move_assign_{}", getpid());
  unlink(path.c_str());
  int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
  REQUIRE(fd != -1);
  close(fd);

  std::atomic<bool> gotData{false};
  wpi::log::FileLogger logger;
  logger = {path, [&gotData](std::string_view) { gotData = true; }};

  CheckDelivery(path, gotData);

  logger = {};
  unlink(path.c_str());
}
#endif
