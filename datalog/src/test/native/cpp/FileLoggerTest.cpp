// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/datalog/FileLogger.hpp"

#include <chrono>
#include <format>
#include <future>
#include <optional>
#include <semaphore>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>

#include "wpi/util/detail/WaitSignal.hpp"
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

  std::packaged_task<void()> run{[path] {
    std::binary_semaphore ready{0};
    std::optional<wpi::log::FileLogger> logger;
    // If a reader starts, let it enter its first wait before destruction.
    // Otherwise ObserveWait releases the semaphore when construction returns.
    (void)wpi::util::detail::ObserveWait(
        ready, [&] { logger.emplace(path, [](std::string_view) {}); });
    ready.acquire();
  }};
  auto done = run.get_future();
  std::thread worker{std::move(run)};
  if (done.wait_for(std::chrono::seconds{30}) != std::future_status::ready) {
    // All state belongs to the worker, even if the destructor never returns.
    worker.detach();
    FAIL("FileLogger did not shut down for a missing file");
  }
  worker.join();
  done.get();
}

static void CheckDelivery(const std::string& path, std::binary_semaphore& ready,
                          std::binary_semaphore& gotData) {
  // The reader has finished its initial seek, so a single append suffices.
  REQUIRE(ready.try_acquire_for(std::chrono::seconds{30}));
  int fd = open(path.c_str(), O_WRONLY | O_APPEND);
  REQUIRE(fd != -1);
  auto written = write(fd, "hello\n", 6);
  close(fd);
  REQUIRE(written == 6);
  REQUIRE(gotData.try_acquire_for(std::chrono::seconds{30}));
}

TEST_CASE("FileLoggerTest ExistingFileDeliversData", "[datalog][file-logger]") {
  auto path = std::format("/tmp/wpi_filelogger_existing_{}", getpid());
  unlink(path.c_str());
  int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
  REQUIRE(fd != -1);
  close(fd);

  std::binary_semaphore ready{0}, gotData{0};
  {
    std::optional<wpi::log::FileLogger> logger;
    (void)wpi::util::detail::ObserveWait(ready, [&] {
      logger.emplace(path, [&gotData](std::string_view) { gotData.release(); });
    });
    CheckDelivery(path, ready, gotData);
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

  std::binary_semaphore ready{0}, gotData{0};
  wpi::log::FileLogger logger;
  (void)wpi::util::detail::ObserveWait(ready, [&] {
    logger = {path, [&gotData](std::string_view) { gotData.release(); }};
  });
  CheckDelivery(path, ready, gotData);

  logger = {};
  unlink(path.c_str());
}
#endif
