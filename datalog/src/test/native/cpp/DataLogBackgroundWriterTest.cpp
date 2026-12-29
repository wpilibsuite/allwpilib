// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/datalog/DataLogBackgroundWriter.hpp"

#ifdef __linux__
#include <signal.h>
#include <sys/resource.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <semaphore>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/datalog/DataLogReader.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/scope"

namespace {

struct MessageLog {
  std::vector<std::string> messages;
  wpi::util::Logger logger{
      [this](unsigned int, const char*, unsigned int, const char* msg) {
        messages.emplace_back(msg);
      }};
};

struct DrainCallbackState {
  DrainCallbackState()
      : releaseFirstDrainFuture{releaseFirstDrain.get_future().share()} {}

  std::promise<void> startupDrainCompleted;
  std::promise<void> firstDrainStarted;
  std::promise<void> releaseFirstDrain;
  std::shared_future<void> releaseFirstDrainFuture;
  std::promise<void> secondDrainStarted;
  int drainCount = 0;
};

struct AutomaticOutputState {
  AutomaticOutputState()
      : outputStarted{outputStartedPromise.get_future().share()} {}

  std::promise<void> outputStartedPromise;
  std::shared_future<void> outputStarted;
  bool outputReported = false;
};

struct TransferDirectories {
  fs::path root =
      fs::temp_directory_path() /
      ("DataLogTransferTest_" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::path source = root / "source";
  fs::path dest = root / "dest";

  TransferDirectories() {
    fs::create_directories(source);
    fs::create_directory(dest);
  }

  ~TransferDirectories() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

template <typename Predicate>
bool WaitFor(Predicate predicate) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
  while (!predicate()) {
    if (std::chrono::steady_clock::now() >= deadline) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  return true;
}

}  // namespace

TEST_CASE("DataLogBackgroundWriterTest TransferPreservesRecords",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  std::vector<uint8_t> payload(128 * 1024, 0xa5);
  MessageLog msglog;
  int entry;
  {
    wpi::log::DataLogBackgroundWriter writer{
        msglog.logger, dirs.source.string(), "test.wpilog", 30.0, "extra"};
    entry = writer.Start("raw", "raw", "metadata", 1);
    writer.AppendRaw(entry, payload, 2000);
    SECTION("unchanged filename") {}
    SECTION("failed rename retains original path") {
      writer.SetFilename("missing/test.wpilog");
    }
    writer.Pause();
    writer.SetDir(dirs.dest.string(), 200000);
    REQUIRE(WaitFor([&] { return writer.GetDir() == dirs.dest.string(); }));
    CHECK_FALSE(fs::exists(dirs.source / "test.wpilog"));
    writer.Resume();
    writer.AppendRaw(entry, payload, 3000);
    writer.SetFilename("renamed.wpilog");
    REQUIRE(WaitFor([&] { return fs::exists(dirs.dest / "renamed.wpilog"); }));
    writer.AppendRaw(entry, payload, 4000);
  }
  auto buffer =
      wpi::util::MemoryBuffer::GetFile((dirs.dest / "renamed.wpilog").string());
  REQUIRE(buffer.has_value());
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  CHECK(reader.GetExtraHeader() == "extra");
  std::vector<int64_t> timestamps;
  int starts = 0;
  for (const auto& record : reader) {
    if (record.IsStart()) {
      ++starts;
    }
    if (record.GetEntry() == entry) {
      CHECK(std::ranges::equal(record.GetRaw(), payload));
      timestamps.push_back(record.GetTimestamp());
    }
  }
  CHECK(starts == 1);
  CHECK(timestamps == std::vector<int64_t>{2000, 3000, 4000});
}

static void CheckFailedTransfer(const TransferDirectories& dirs,
                                uint64_t maxSize) {
  bool collision = fs::exists(dirs.dest / "test.wpilog");
  MessageLog msglog;
  int entry;
  {
    wpi::log::DataLogBackgroundWriter writer{
        msglog.logger, dirs.source.string(), "test.wpilog", 30.0};
    entry = writer.Start("integer", "int64", {}, 1);
    writer.AppendInteger(entry, 42, 2);
    writer.SetDir(dirs.dest.string(), maxSize);
    writer.AppendInteger(entry, 43, 3);
    // Destruction drains both the records and the pending transfer request.
  }
  auto buffer =
      wpi::util::MemoryBuffer::GetFile((dirs.source / "test.wpilog").string());
  REQUIRE(buffer.has_value());
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  std::vector<int64_t> values;
  for (const auto& record : reader) {
    int64_t value;
    if (record.GetEntry() == entry && record.GetInteger(&value)) {
      values.push_back(value);
    }
  }
  CHECK(values == std::vector<int64_t>{42, 43});
  if (collision) {
    CHECK(fs::file_size(dirs.dest / "test.wpilog") == 11);
  } else {
    CHECK_FALSE(fs::exists(dirs.dest / "test.wpilog"));
  }
}

TEST_CASE("DataLogBackgroundWriterTest FailedTransferKeepsOriginal",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  SECTION("size limit includes buffered records") {
    CheckFailedTransfer(dirs, 12);
  }
  SECTION("missing destination") {
    fs::remove(dirs.dest);
    CheckFailedTransfer(dirs, 100000);
  }
  SECTION("existing destination") {
    fs::ofstream{dirs.dest / "test.wpilog"} << "preserve me";
    CheckFailedTransfer(dirs, 100000);
  }
}

TEST_CASE("DataLogBackgroundWriterTest TransferAfterFailedRetry",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  auto dir = dirs.root / "missing";
  MessageLog messages;
  bool fits = GENERATE(false, true);
  CAPTURE(fits);
  {
    wpi::log::DataLogBackgroundWriter writer{messages.logger, dir.string(),
                                             "first.wpilog", 30.0, "extra"};
    REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() == 0; }));
    // Keep the directory unavailable through the transfer's silent retry.
    writer.SetDir(dirs.dest.string(), fits ? 17 : 12);
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    fs::create_directory(dir);
    writer.Resume();
    if (fits) {
      REQUIRE(WaitFor([&] { return writer.GetDir() == dirs.dest.string(); }));
    } else {
      REQUIRE(WaitFor([&] { return fs::exists(dir / "first.wpilog"); }));
      writer.SetFilename("renamed.wpilog");
      REQUIRE(WaitFor([&] {
        return fs::exists(dir / "renamed.wpilog") ||
               fs::exists(dirs.dest / "renamed.wpilog");
      }));
    }
  }
  if (fits) {
    CHECK(fs::file_size(dirs.dest / "first.wpilog") == 17);
  } else {
    REQUIRE(fs::is_empty(dirs.dest));
    CHECK(fs::file_size(dir / "renamed.wpilog") == 17);
  }
}

TEST_CASE("DataLogBackgroundWriterTest TransferWithoutBufferedRecords",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  MessageLog msglog;
  wpi::log::DataLogBackgroundWriter writer{msglog.logger, dirs.source.string(),
                                           "test.wpilog", 0.01};
  REQUIRE(WaitFor([&] {
    std::error_code ec;
    return fs::file_size(dirs.source / "test.wpilog", ec) == 12 && !ec;
  }));
  writer.SetDir(dirs.dest.string(), 12);
  REQUIRE(WaitFor([&] { return writer.GetDir() == dirs.dest.string(); }));
  CHECK(fs::file_size(dirs.dest / "test.wpilog") == 12);
}

TEST_CASE("DataLogBackgroundWriterTest AppendDuringTransfer",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  std::promise<void> copiedPromise;
  auto copied = copiedPromise.get_future();
  std::promise<void> releasePromise;
  auto release = releasePromise.get_future();
  wpi::util::Logger logger{
      [&](unsigned int, const char*, unsigned int, const char* message) {
        if (std::string_view{message}.starts_with("Transferred log to")) {
          copiedPromise.set_value();
          release.wait();
        }
      }};
  auto writer = std::make_unique<wpi::log::DataLogBackgroundWriter>(
      logger, dirs.source.string(), "test.wpilog", 30.0);
  int entry = writer->Start("integer", "int64", {}, 1);
  writer->AppendInteger(entry, 42, 2);
  writer->SetDir(dirs.dest.string(), 100000);
  bool didCopy =
      copied.wait_for(std::chrono::seconds{2}) == std::future_status::ready;
  if (!didCopy) {
    releasePromise.set_value();
    writer.reset();
    FAIL("background transfer did not complete");
  }
  // Hold the writer in the transfer, then append and request another flush.
  auto producer = std::async(std::launch::async, [&] {
    writer->AppendInteger(entry, 43, 3);
    writer->Flush();
  });
  bool appended =
      producer.wait_for(std::chrono::seconds{1}) == std::future_status::ready;
  releasePromise.set_value();
  producer.get();
  writer.reset();
  REQUIRE(appended);

  auto buffer =
      wpi::util::MemoryBuffer::GetFile((dirs.dest / "test.wpilog").string());
  REQUIRE(buffer.has_value());
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  std::vector<int64_t> values;
  for (const auto& record : reader) {
    int64_t value;
    if (record.GetEntry() == entry && record.GetInteger(&value)) {
      values.push_back(value);
    }
  }
  CHECK(values == std::vector<int64_t>{42, 43});
}

TEST_CASE("DataLogBackgroundWriterTest LargeHeaderResumesAfterDrain",
          "[datalog][background-writer]") {
  std::string extraHeader(1024 * 1024, 'x');
  MessageLog msglog;
  std::vector<uint8_t> output;
  std::promise<void> headerWrittenPromise;
  auto headerWritten = headerWrittenPromise.get_future();
  bool headerWasWritten = false;
  int entry;
  {
    wpi::log::DataLogBackgroundWriter writer{
        msglog.logger,
        [&](std::span<const uint8_t> data) {
          output.insert(output.end(), data.begin(), data.end());
          if (!headerWasWritten && output.size() >= extraHeader.size() + 12) {
            headerWasWritten = true;
            headerWrittenPromise.set_value();
          }
        },
        30.0, extraHeader};

    REQUIRE(headerWritten.wait_for(std::chrono::seconds{2}) ==
            std::future_status::ready);
    entry = writer.Start("integer", "int64", {}, 1);
    writer.AppendInteger(entry, 42, 2);
  }

  REQUIRE(msglog.messages.size() == 1);
  CHECK(msglog.messages[0].starts_with("outgoing buffers exceeded threshold"));
  wpi::log::DataLogReader reader{
      wpi::util::MemoryBuffer::GetMemBufferCopy(output, "large-header")};
  REQUIRE(reader.IsValid());
  CHECK(reader.GetExtraHeader() == extraHeader);
  bool found = false;
  for (const auto& record : reader) {
    int64_t value;
    if (record.GetEntry() == entry && record.GetInteger(&value) &&
        value == 42) {
      found = true;
    }
  }
  CHECK(found);
}

TEST_CASE("DataLogBackgroundWriterTest ConcurrentDrainDoesNotDeadlock",
          "[datalog][background-writer]") {
  auto msglog = std::make_shared<MessageLog>();
  auto writer = std::make_unique<wpi::log::DataLogBackgroundWriter>(
      // Keep the logger alive if the writer is leaked on a deadlock.
      msglog->logger, [msglog](std::span<const uint8_t>) {}, 0.0);
  auto* writerPtr = writer.get();
  int entry = writerPtr->Start("raw", "raw", {}, 1);
  auto payload = std::make_shared<std::vector<uint8_t>>(2 * 1024 * 1024);
  std::promise<void> complete;
  auto completed = complete.get_future();
  std::thread producer{
      [writerPtr, payload, entry, complete = std::move(complete)]() mutable {
        for (int i = 0; i < 8; ++i) {
          writerPtr->AppendRaw(entry, *payload, i + 2);
          writerPtr->Flush();
        }
        complete.set_value();
      }};

  if (completed.wait_for(std::chrono::seconds{2}) !=
      std::future_status::ready) {
    producer.detach();
    writer.release();
    FAIL("background producer and writer deadlocked");
  }
  producer.join();
  writer.reset();
  CHECK_FALSE(msglog->messages.empty());
  CHECK(msglog->messages.size() <= 8);
  for (const auto& message : msglog->messages) {
    CHECK(message.starts_with("outgoing buffers exceeded threshold"));
  }
}

TEST_CASE("DataLogBackgroundWriterTest NegativePeriodFlushesAutomatically",
          "[datalog][background-writer]") {
  auto callbackState = std::make_shared<AutomaticOutputState>();
  auto writer = std::make_unique<wpi::log::DataLogBackgroundWriter>(
      [callbackState](std::span<const uint8_t> data) {
        if (!data.empty() && !callbackState->outputReported) {
          callbackState->outputReported = true;
          callbackState->outputStartedPromise.set_value();
        }
      },
      -1.0);

  int entry = writer->Start("raw", "raw", {}, 1);
  writer->AppendRaw(entry, std::vector<uint8_t>{1}, 2);

  bool outputWasPrompt =
      callbackState->outputStarted.wait_for(std::chrono::seconds{1}) ==
      std::future_status::ready;
  writer.reset();
  REQUIRE(outputWasPrompt);
}

TEST_CASE("DataLogBackgroundWriterTest FlushWakesAfterBlockedDrain",
          "[datalog][background-writer]") {
  auto callbackState = std::make_shared<DrainCallbackState>();
  auto startupDrainCompleted =
      callbackState->startupDrainCompleted.get_future();
  auto firstDrainStarted = callbackState->firstDrainStarted.get_future();
  auto secondDrainStarted = callbackState->secondDrainStarted.get_future();
  auto writer = std::make_unique<wpi::log::DataLogBackgroundWriter>(
      [callbackState](std::span<const uint8_t> data) {
        if (data.empty()) {
          return;
        }
        if (++callbackState->drainCount == 1) {
          callbackState->startupDrainCompleted.set_value();
        } else if (callbackState->drainCount == 2) {
          callbackState->firstDrainStarted.set_value();
          callbackState->releaseFirstDrainFuture.wait();
        } else if (callbackState->drainCount == 3) {
          callbackState->secondDrainStarted.set_value();
        }
      },
      30.0);

  auto startupDeadline =
      std::chrono::steady_clock::now() + std::chrono::seconds{2};
  do {
    writer->Flush();
    if (startupDrainCompleted.wait_for(std::chrono::milliseconds{10}) ==
        std::future_status::ready) {
      break;
    }
  } while (std::chrono::steady_clock::now() < startupDeadline);

  if (startupDrainCompleted.wait_for(std::chrono::seconds{0}) !=
      std::future_status::ready) {
    callbackState->releaseFirstDrain.set_value();
    writer.reset();
    FAIL("background writer startup drain did not complete");
  }

  int entry = writer->Start("raw", "raw", {}, 1);
  std::vector<uint8_t> payload{1};
  writer->AppendRaw(entry, payload, 2);
  auto firstDrainDeadline =
      std::chrono::steady_clock::now() + std::chrono::seconds{2};
  do {
    writer->Flush();
    if (firstDrainStarted.wait_for(std::chrono::milliseconds{10}) ==
        std::future_status::ready) {
      break;
    }
  } while (std::chrono::steady_clock::now() < firstDrainDeadline);

  if (firstDrainStarted.wait_for(std::chrono::seconds{0}) !=
      std::future_status::ready) {
    callbackState->releaseFirstDrain.set_value();
    writer.reset();
    FAIL("first data drain did not start");
  }

  writer->AppendRaw(entry, payload, 3);
  writer->Flush();
  callbackState->releaseFirstDrain.set_value();

  bool secondDrainWasPrompt =
      secondDrainStarted.wait_for(std::chrono::seconds{1}) ==
      std::future_status::ready;
  writer.reset();
  REQUIRE(secondDrainWasPrompt);
}

TEST_CASE("DataLogBackgroundWriterTest RotateWithPendingEntryChanges",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  auto path = dirs.source / "test.wpilog";
  // Each fits below the automatic flush threshold, but together they cross it.
  std::string header(300 * 1024, 'h');
  std::string payload(300 * 1024, 'x');
  int entry;
  {
    MessageLog messages;
    wpi::log::DataLogBackgroundWriter writer{
        messages.logger, dirs.source.string(), "test.wpilog", 30.0, header};
    entry = writer.Start("value", "int64", "original");
    writer.Flush();
    REQUIRE(WaitFor([&] {
      std::error_code ec;
      return fs::file_size(path, ec) > header.size() && !ec;
    }));
    fs::rename(path, dirs.source / "old.wpilog");
    writer.AppendInteger(entry, 42, 0);
    writer.SetMetadata(entry, "changed");
    writer.Finish(entry);
    REQUIRE(writer.Start("value", "string") == entry);
    writer.AppendString(entry, payload, 0);

    // Wake the worker without flushing until it detects the missing file.
    REQUIRE(WaitFor([&] {
      writer.SetFilename("test.wpilog");
      return fs::exists(path);
    }));
    REQUIRE(WaitFor([&] {
      std::error_code ec;
      return fs::file_size(path, ec) >= header.size() + payload.size() && !ec;
    }));
  }

  auto buffer = wpi::util::MemoryBuffer::GetFile(path.string());
  REQUIRE(buffer);
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  std::vector<std::string_view> events;
  for (const auto& record : reader) {
    wpi::log::StartRecordData start;
    wpi::log::MetadataRecordData change;
    if (record.GetStartData(&start)) {
      CHECK(start.entry == entry);
      events.push_back(start.type);
      events.push_back(start.metadata);
    } else if (record.GetSetMetadataData(&change)) {
      events.push_back(change.metadata);
    } else if (record.IsFinish()) {
      events.push_back("finish");
    } else {
      REQUIRE(record.GetEntry() == entry);
      events.push_back("value");
    }
  }
  CHECK(events == std::vector<std::string_view>{"int64", "original", "value",
                                                "changed", "finish", "string",
                                                "", "value"});
}

TEST_CASE("DataLogBackgroundWriterTest FailedRotation",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  bool shutdown = false;
  SECTION("one rename survives a failed rotation") {}
  SECTION("shutdown rejects retries from the failure logger") {
    shutdown = true;
  }
  std::binary_semaphore renamed{0};
  std::binary_semaphore failed{0};
  int failures = 0;
  wpi::log::DataLogBackgroundWriter* target = nullptr;
  wpi::util::Logger logger{
      [&](unsigned int, const char*, unsigned int, const char* message) {
        std::string_view msg{message};
        if (msg.starts_with("Renamed log file")) {
          renamed.release();
        } else if (msg == "Could not open log file, no log being saved") {
          ++failures;
          if (shutdown) {
            // Bound the callback so a regression fails instead of hanging.
            if (failures < 5) {
              target->Resume();
            }
          } else {
            failed.release();
          }
        }
      }};
  auto path = dirs.source / "requested.wpilog";
  {
    wpi::log::DataLogBackgroundWriter writer{logger, dirs.source.string(),
                                             "first.wpilog", 30.0};
    target = &writer;
    int entry = writer.Start("value", "int64");
    writer.AppendInteger(entry, 42, 0);
    // Every tenth update checks for deletion. Wait for each rename so the
    // worker cannot coalesce them, then trigger rotation with a single request.
    for (int i = 1; i <= 9; ++i) {
      writer.SetFilename(std::to_string(i) + ".wpilog");
      REQUIRE(renamed.try_acquire_for(std::chrono::seconds{2}));
    }
    fs::rename(dirs.source / "9.wpilog", dirs.dest / "old.wpilog");
    fs::rename(dirs.source, dirs.root / "away");
    if (!shutdown) {
      writer.SetFilename("requested.wpilog");
      REQUIRE(failed.try_acquire_for(std::chrono::seconds{2}));
      fs::create_directory(dirs.source);
      writer.Flush();
    }
    // Otherwise the destructor's flush is the tenth update.
  }
  CHECK(failures == 1);
  if (!shutdown) {
    auto buffer = wpi::util::MemoryBuffer::GetFile(path.string());
    REQUIRE(buffer);
    wpi::log::DataLogReader reader{std::move(*buffer)};
    REQUIRE(reader.IsValid());
    std::vector<int64_t> values;
    for (const auto& record : reader) {
      int64_t value;
      if (!record.IsControl() && record.GetInteger(&value)) {
        values.push_back(value);
      }
    }
    CHECK(values == std::vector<int64_t>{42});
  }
}

TEST_CASE("DataLogBackgroundWriterTest RotationNumberAfterRetry",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  MessageLog messages;
  bool resume = GENERATE(false, true);
  CAPTURE(resume);
  wpi::log::DataLogBackgroundWriter writer{
      messages.logger, dirs.source.string(), "Event_Q123.wpilog", 0.01};
  auto first = dirs.source / "Event_Q123.wpilog";
  auto second = dirs.source / "Event_Q123.2.wpilog";
  auto third = dirs.source / "Event_Q123.3.wpilog";
  REQUIRE(WaitFor([&] { return fs::exists(first); }));
  fs::rename(first, dirs.dest / "first.wpilog");
  fs::rename(dirs.source, dirs.root / "away");
  REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() == 0; }));
  fs::create_directory(dirs.source);
  if (resume) {
    writer.Resume();
  }
  REQUIRE(WaitFor([&] { return fs::exists(second); }));
  fs::rename(second, dirs.dest / "second.wpilog");
  REQUIRE(WaitFor([&] { return fs::exists(third); }));
  CHECK_FALSE(fs::exists(dirs.source / "Event_Q123.2.2.wpilog"));
}

TEST_CASE("DataLogBackgroundWriterTest ImmediateStopAndResume",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  std::promise<void> opening;
  std::promise<void> release;
  auto resumeOpening = release.get_future().share();
  std::vector<std::string> openedFiles;
  wpi::util::Logger logger{
      [&](unsigned int, const char*, unsigned int, const char* message) {
        if (std::string_view{message}.starts_with("Logging to")) {
          openedFiles.emplace_back(message);
          if (openedFiles.size() == 1) {
            opening.set_value();
            resumeOpening.wait();
          }
        }
      }};

  auto producer = std::async(std::launch::async, [&] {
    auto writer = std::make_unique<wpi::log::DataLogBackgroundWriter>(
        logger, dirs.source.string(), "first.wpilog", 30.0);
    int entry = writer->Start("values", "int64", "first");
    writer->AppendInteger(entry, 42, 0);
    writer->Stop();
    writer->AppendInteger(entry, -1, 0);  // ignored while stopped
    writer->SetFilename("second.wpilog");
    writer->SetMetadata(entry, "second");
    writer->Resume();
    writer->Resume();
    writer->SetMetadata(entry, "during second");
    writer->AppendInteger(entry, 84, 0);
    writer->Stop();
    writer->SetFilename("third.wpilog");
    writer->SetMetadata(entry, "third");
    writer->Resume();
    writer->AppendInteger(entry, 126, 0);
    writer->Stop();
    return std::pair{std::move(writer), entry};
  });
  // All three files are queued while the worker is still opening the first.
  auto opened = opening.get_future().wait_for(std::chrono::seconds{2});
  auto queued = producer.wait_for(std::chrono::seconds{2});
  release.set_value();
  REQUIRE(opened == std::future_status::ready);
  REQUIRE(queued == std::future_status::ready);

  auto [writer, entry] = producer.get();
  REQUIRE(WaitFor([&] {
    std::error_code ec;
    return fs::file_size(dirs.source / "third.wpilog", ec) > 0 && !ec;
  }));
  writer.reset();  // join before reading the completed files

  REQUIRE(openedFiles.size() == 3);
  std::vector<int64_t> values;
  size_t index = 0;
  for (auto name : {"first.wpilog", "second.wpilog", "third.wpilog"}) {
    CHECK(openedFiles[index].find(name) != std::string::npos);
    ++index;
    auto buffer =
        wpi::util::MemoryBuffer::GetFile((dirs.source / name).string());
    REQUIRE(buffer);
    wpi::log::DataLogReader reader{std::move(*buffer)};
    REQUIRE(reader.IsValid());
    bool started = false;
    std::string_view metadata;
    for (const auto& record : reader) {
      wpi::log::StartRecordData start;
      wpi::log::MetadataRecordData change;
      if (record.GetStartData(&start)) {
        CHECK_FALSE(started);
        CHECK(start.entry == entry);
        CHECK(start.name == "values");
        CHECK(start.type == "int64");
        metadata = start.metadata;
        started = true;
      } else if (record.GetSetMetadataData(&change)) {
        REQUIRE(started);
        CHECK(change.entry == entry);
        metadata = change.metadata;
      } else {
        REQUIRE(started);
        REQUIRE(record.GetEntry() == entry);
        int64_t value;
        REQUIRE(record.GetInteger(&value));
        if (value == 42) {
          CHECK(metadata == "first");
        } else if (value == 84) {
          CHECK(metadata == "during second");
        } else if (value == 126) {
          CHECK(metadata == "third");
        }
        values.push_back(value);
      }
    }
    CHECK(started);
  }
  CHECK(values == std::vector<int64_t>{42, 84, 126});
}

TEST_CASE("DataLogBackgroundWriterTest CallbackCanStopAndResume",
          "[datalog][background-writer]") {
  std::atomic<wpi::log::DataLogBackgroundWriter*> target{nullptr};
  std::vector<uint8_t> output;
  int eof = 0;
  std::promise<void> stopped;
  auto complete = stopped.get_future();
  {
    wpi::log::DataLogBackgroundWriter writer{
        [&](std::span<const uint8_t> data) {
          if (data.empty()) {
            ++eof;
            return;
          }
          output.insert(output.end(), data.begin(), data.end());
          if (auto* current = target.exchange(nullptr)) {
            int id = current->Start("changing", "int64");
            current->AppendInteger(id, -1, 0);  // ignored while stopped
            current->Resume();
            current->AppendInteger(id, 84, 0);
            current->Finish(id);
            id = current->Start("changing", "string");
            current->AppendString(id, "done", 0);
            current->Stop();
            stopped.set_value();
          }
        },
        30.0};
    int id = writer.Start("changing", "int64");
    writer.AppendInteger(id, 42, 0);
    writer.Finish(id);
    target = &writer;
    writer.Stop();
    REQUIRE(complete.wait_for(std::chrono::seconds{2}) ==
            std::future_status::ready);
  }
  CHECK(eof == 1);
  wpi::log::DataLogReader reader{
      wpi::util::MemoryBuffer::GetMemBufferCopy(output, "callback")};
  REQUIRE(reader.IsValid());
  std::vector<std::string_view> types;
  std::vector<int64_t> integers;
  std::vector<std::string_view> strings;
  for (const auto& record : reader) {
    wpi::log::StartRecordData start;
    if (record.GetStartData(&start)) {
      CHECK(start.name == "changing");
      types.push_back(start.type);
    } else if (!record.IsControl()) {
      REQUIRE_FALSE(types.empty());
      if (types.back() == "int64") {
        int64_t value;
        REQUIRE(record.GetInteger(&value));
        integers.push_back(value);
      } else {
        std::string_view value;
        REQUIRE(record.GetString(&value));
        strings.push_back(value);
      }
    }
  }
  CHECK(types == std::vector<std::string_view>{"int64", "int64", "string"});
  CHECK(integers == std::vector<int64_t>{42, 84});
  CHECK(strings == std::vector<std::string_view>{"done"});
}

TEST_CASE("DataLogBackgroundWriterTest LoggerCanReenterWriter",
          "[datalog][background-writer]") {
  std::promise<int> result;
  auto completed = result.get_future();
  std::thread producer{[result = std::move(result)]() mutable {
    std::atomic<int> reports = 0;
    std::promise<void> drained;
    wpi::log::DataLogBackgroundWriter* target = nullptr;
    wpi::util::Logger logger{
        [&](unsigned int, const char*, unsigned int, const char* message) {
          std::string_view msg{message};
          if (msg.starts_with("type mismatch")) {
            if (target->GetDir().empty()) {
              ++reports;
            }
          } else if (msg.starts_with("outgoing buffers exceeded")) {
            target->Flush();
            ++reports;
          }
        }};
    {
      bool notified = false;
      wpi::log::DataLogBackgroundWriter writer{
          logger,
          [&](std::span<const uint8_t> data) {
            if (!data.empty() && !notified) {
              notified = true;
              drained.set_value();
            }
          },
          30.0};
      target = &writer;
      int id = writer.Start("raw", "raw");
      writer.Start("raw", "string");
      writer.AppendRaw(id, std::vector<uint8_t>(2 * 1024 * 1024), 0);
      drained.get_future().wait();
    }
    result.set_value(reports);
  }};
  if (completed.wait_for(std::chrono::seconds{2}) !=
      std::future_status::ready) {
    producer.detach();
    FAIL("logger deadlocked on writer reentry");
  }
  producer.join();
  CHECK(completed.get() == 2);
}

TEST_CASE("DataLogBackgroundWriterTest RetryFromOpenFailureLogger",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  auto dir = dirs.root / "missing";
  std::promise<wpi::log::DataLogBackgroundWriter*> ready;
  auto target = ready.get_future().share();
  std::promise<void> retried;
  wpi::util::Logger logger{
      [&](unsigned int, const char*, unsigned int, const char* message) {
        if (std::string_view{message} ==
            "Could not open log file, no log being saved") {
          auto* writer = target.get();
          fs::create_directory(dir);
          writer->SetFilename("retry.wpilog");
          writer->Resume();
          // The worker cannot open the file until this callback returns.
          int transient = writer->Start("transient", "boolean", {}, 1000);
          writer->Finish(transient, 2000);
          int entry = writer->Start("value", "int64", "initial", 3000);
          writer->SetMetadata(entry, "changed", 4000);
          writer->AppendInteger(entry, 42, 5000);
          retried.set_value();
        }
      }};
  {
    wpi::log::DataLogBackgroundWriter writer{logger, dir.string(),
                                             "first.wpilog", 30.0};
    ready.set_value(&writer);
    REQUIRE(retried.get_future().wait_for(std::chrono::seconds{2}) ==
            std::future_status::ready);
  }
  auto buffer =
      wpi::util::MemoryBuffer::GetFile((dir / "retry.wpilog").string());
  REQUIRE(buffer);
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  std::vector<int64_t> timestamps;
  std::vector<int64_t> values;
  for (const auto& record : reader) {
    timestamps.push_back(record.GetTimestamp());
    int64_t value;
    if (!record.IsControl() && record.GetInteger(&value)) {
      values.push_back(value);
    }
  }
  CHECK(timestamps == std::vector<int64_t>{1000, 2000, 3000, 4000, 5000});
  CHECK(values == std::vector<int64_t>{42});
}

TEST_CASE("DataLogBackgroundWriterTest FlushAfterFailedOpen",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  auto dir = dirs.root / "missing";
  auto path = dir / "first.wpilog";
  std::binary_semaphore lastAttempt{0};
  std::binary_semaphore release{0};
  int attempts = 0;
  wpi::util::Logger logger{[&](unsigned int, const char*, unsigned int,
                               const char* message) {
    if (std::string_view{message}.starts_with("Could not open log file '") &&
        ++attempts == 5) {
      lastAttempt.release();
      release.acquire();
    }
  }};
  {
    wpi::log::DataLogBackgroundWriter writer{logger, dir.string(),
                                             "first.wpilog", 30.0};
    // Release before the writer joins, even if no section matches the filter.
    wpi::util::scope_exit unblock{[&] { release.release(); }};
    REQUIRE(lastAttempt.try_acquire_for(std::chrono::seconds{2}));
    writer.AppendInteger(writer.Start("value", "int64"), 42, 0);
    fs::create_directory(dir);
    SECTION("shutdown before the worker publishes the failure") {}
    SECTION("flush and stop before the worker publishes the failure") {
      writer.Flush();
      writer.Stop();
    }
    SECTION("after the failure is published") {
      unblock.release();
      release.release();
      REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() == 0; }));
      SECTION("explicit flush before the retry timeout") {
        writer.Flush();
        REQUIRE(WaitFor([&] {
          std::error_code ec;
          return fs::file_size(path, ec) > 12 && !ec;
        }));
      }
      SECTION("flush followed by stop") {
        writer.Flush();
        writer.Stop();
      }
      SECTION("shutdown before the retry timeout") {}
    }
  }
  auto buffer = wpi::util::MemoryBuffer::GetFile(path.string());
  REQUIRE(buffer);
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  std::vector<int64_t> values;
  for (const auto& record : reader) {
    int64_t value;
    if (!record.IsControl() && record.GetInteger(&value)) {
      values.push_back(value);
    }
  }
  CHECK(values == std::vector<int64_t>{42});
}

TEST_CASE("DataLogBackgroundWriterTest ResumeAfterFailedOpen",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  auto missingDir = dirs.root / "missing";
  int entry;
  int other;
  int schema;
  {
    std::promise<void> queued;
    auto pending = queued.get_future().share();
    std::binary_semaphore failed{0};
    wpi::util::Logger logger{[&](unsigned int, const char*, unsigned int,
                                 const char* message) {
      if (std::string_view{message}.starts_with("Could not open log file '")) {
        pending.wait();
      } else if (std::string_view{message} ==
                 "Could not open log file, no log being saved") {
        failed.release();
      }
    }};
    wpi::log::DataLogBackgroundWriter writer{logger, missingDir.string(),
                                             "first.wpilog", 30.0};
    entry = writer.Start("value", "int64", "initial");
    writer.AppendInteger(entry, 21, 0);
    other = writer.Start("other", "boolean");
    schema = writer.Start("/.schema/struct:Test", "raw");
    queued.set_value();
    REQUIRE(failed.try_acquire_for(std::chrono::seconds{2}));
    REQUIRE(writer.GetBufferFreeSpace() == 0);

    SECTION("explicit stop") {
      writer.Stop();
      std::string metadata(4096, 'x');
      for (int i = 0; i < 512; ++i) {
        writer.SetMetadata(entry, metadata);
      }
    }
    SECTION("failed retries do not buffer intermediate metadata") {
      for (int i = 0; i < 40; ++i) {
        writer.SetMetadata(entry,
                           std::string(65536, static_cast<char>('A' + i)));
        writer.Resume();
        REQUIRE(failed.try_acquire_for(std::chrono::seconds{2}));
      }
    }
    writer.SetMetadata(entry, "latest");
    writer.Finish(other);
    REQUIRE(writer.Start("other", "string") == other);
    // Register a new schema under a name already present in the retained log.
    writer.Finish(schema);
    writer.AddSchema("struct:Test", "structschema", "int32 x");
    writer.AppendInteger(entry, -1, 0);
    fs::create_directory(missingDir);
    writer.SetFilename("retry.wpilog");
    writer.Resume();
    writer.AppendInteger(entry, 42, 0);
    writer.AppendString(other, "done", 0);
  }

  auto buffer =
      wpi::util::MemoryBuffer::GetFile((missingDir / "retry.wpilog").string());
  REQUIRE(buffer);
  REQUIRE((*buffer)->GetBuffer().size() < 1024);
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  std::vector<int64_t> values;
  std::vector<std::string_view> events;
  std::vector<std::string_view> otherEvents;
  std::vector<std::string_view> schemaEvents;
  for (const auto& record : reader) {
    wpi::log::StartRecordData start;
    wpi::log::MetadataRecordData change;
    int finished;
    int64_t value;
    if (record.GetStartData(&start)) {
      if (start.entry == entry) {
        events.push_back(start.metadata);
      } else if (start.entry == other) {
        otherEvents.push_back(start.type);
      } else if (start.entry == schema) {
        schemaEvents.push_back(start.type);
      }
    } else if (record.GetFinishEntry(&finished)) {
      if (finished == schema) {
        schemaEvents.push_back("finish");
      } else {
        CHECK(finished == other);
        otherEvents.push_back("finish");
      }
    } else if (record.GetSetMetadataData(&change)) {
      CHECK(change.entry == entry);
      events.push_back(change.metadata);
    } else if (record.GetEntry() == entry && record.GetInteger(&value)) {
      events.push_back("value");
      values.push_back(value);
    } else if (!record.IsControl()) {
      std::string_view str;
      REQUIRE(record.GetString(&str));
      if (record.GetEntry() == schema) {
        schemaEvents.push_back(str);
      }
      events.push_back(str);
    }
  }
  CHECK(values == std::vector<int64_t>{21, 42});
  CHECK(otherEvents ==
        std::vector<std::string_view>{"boolean", "finish", "string"});
  CHECK(schemaEvents == std::vector<std::string_view>{
                            "raw", "finish", "structschema", "int32 x"});
  CHECK(events == std::vector<std::string_view>{"initial", "value", "latest",
                                                "int32 x", "value", "done"});
}

TEST_CASE("DataLogBackgroundWriterTest RetryWithInvalidFilename",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  auto dir = dirs.root / "missing";
  MessageLog msglog;
  bool flush = false;
  SECTION("automatic retry") {}
  SECTION("explicit flush") {
    flush = true;
  }
  {
    wpi::log::DataLogBackgroundWriter writer{msglog.logger, dir.string(),
                                             std::string(300, 'x'),
                                             flush ? 30.0 : 0.01};
    REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() == 0; }));
    fs::create_directory(dir);
    if (flush) {
      writer.Flush();
    }
    REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() != 0; }));
    writer.AppendInteger(writer.Start("value", "int64"), 42, 0);
  }
  auto files = fs::directory_iterator{dir};
  REQUIRE(files != fs::directory_iterator{});
  auto path = files->path();
  CHECK(path.filename().string().starts_with("wpilog_"));
  CHECK(fs::file_size(path) > 12);
  CHECK(++files == fs::directory_iterator{});
}

TEST_CASE("DataLogBackgroundWriterTest ResumeDrainsFullHeader",
          "[datalog][background-writer]") {
  TransferDirectories dirs;
  auto dir = dirs.root / "missing";
  std::string header(1024 * 1024, 'h');
  std::binary_semaphore failed{0};
  wpi::util::Logger logger{
      [&](unsigned int, const char*, unsigned int, const char* message) {
        if (std::string_view{message} ==
            "Could not open log file, no log being saved") {
          failed.release();
        }
      }};
  {
    wpi::log::DataLogBackgroundWriter writer{logger, dir.string(),
                                             "first.wpilog", 30.0, header};
    REQUIRE(failed.try_acquire_for(std::chrono::seconds{2}));
    // Consume the header's pending flush while the directory is still missing.
    writer.Stop();
    writer.Resume();
    REQUIRE(failed.try_acquire_for(std::chrono::seconds{2}));
    fs::create_directory(dir);
    writer.SetFilename("retry.wpilog");
    writer.Resume();
    REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() != 0; }));
    writer.AppendInteger(writer.Start("value", "int64"), 42, 0);
  }
  auto buffer =
      wpi::util::MemoryBuffer::GetFile((dir / "retry.wpilog").string());
  REQUIRE(buffer);
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  CHECK(reader.GetExtraHeader().size() == header.size());
  std::vector<int64_t> values;
  for (const auto& record : reader) {
    int64_t value;
    if (!record.IsControl() && record.GetInteger(&value)) {
      values.push_back(value);
    }
  }
  CHECK(values == std::vector<int64_t>{42});
}

static void CheckAutomaticOpenRetry(bool stop) {
  TransferDirectories dirs;
  auto dir = dirs.root / "missing";
  auto path = dir / "first.wpilog";
  MessageLog msglog;
  {
    wpi::log::DataLogBackgroundWriter writer{msglog.logger, dir.string(),
                                             "first.wpilog", 0.01};
    REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() == 0; }));
    int entry = writer.Start("value", "int64", "pending");
    if (stop) {
      writer.Stop();
      fs::create_directory(dir);
      std::this_thread::sleep_for(std::chrono::milliseconds{300});
      CHECK_FALSE(fs::exists(path));
      CHECK(writer.GetBufferFreeSpace() == 0);
      writer.SetFilename("first.wpilog");
      writer.Resume();
    } else {
      fs::create_directory(dir);
      REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() != 0; }));
    }
    writer.AppendInteger(entry, 42, 0);
  }
  auto buffer = wpi::util::MemoryBuffer::GetFile(path.string());
  REQUIRE(buffer);
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  auto record = reader.begin();
  REQUIRE(record != reader.end());
  wpi::log::StartRecordData start;
  REQUIRE((*record).GetStartData(&start));
  CHECK(start.metadata == "pending");
  REQUIRE(++record != reader.end());
  int64_t value;
  REQUIRE((*record).GetInteger(&value));
  CHECK(value == 42);
}

TEST_CASE("DataLogBackgroundWriterTest AutomaticOpenRetry",
          "[datalog][background-writer]") {
  SECTION("directory becomes available") {
    CheckAutomaticOpenRetry(false);
  }
  SECTION("stop cancels retries until resumed") {
    CheckAutomaticOpenRetry(true);
  }
}

#ifdef __linux__
static void CheckRestartDuringWriteFailure(bool fillBuffer, bool transfer) {
  TransferDirectories dirs;
  constexpr size_t PAYLOAD_SIZE = 1024 * 1024;
  std::promise<void> failed;
  std::promise<void> release;
  auto resume = release.get_future();
  wpi::util::Logger logger{[&](unsigned int, const char*, unsigned int,
                               const char* message) {
    if (std::string_view{message}.starts_with("Error writing to log file")) {
      failed.set_value();
      resume.wait();
    }
  }};
  int entry;
  int payload;
  {
    wpi::log::DataLogBackgroundWriter writer{logger, dirs.source.string(),
                                             "first.wpilog", 30.0};
    wpi::util::scope_exit unblock{[&] { release.set_value(); }};
    entry = writer.Start("value", "int64", "original");
    payload = writer.Start("payload", "raw");
    writer.AppendRaw(payload, std::vector<uint8_t>(8192), 0);
    {
      // Force EFBIG on the first file only. Restore the process limits before
      // releasing the worker to open the second file.
      struct rlimit original;
      REQUIRE(getrlimit(RLIMIT_FSIZE, &original) == 0);
      struct sigaction ignore{}, previous{};
      ignore.sa_handler = SIG_IGN;
      sigemptyset(&ignore.sa_mask);
      REQUIRE(sigaction(SIGXFSZ, &ignore, &previous) == 0);
      wpi::util::scope_exit restore{[&] {
        setrlimit(RLIMIT_FSIZE, &original);
        sigaction(SIGXFSZ, &previous, nullptr);
      }};
      struct rlimit limit{4096, original.rlim_max};
      REQUIRE(setrlimit(RLIMIT_FSIZE, &limit) == 0);
      if (transfer) {
        writer.SetDir(dirs.dest.string(), 100000);
      } else {
        writer.Flush();
      }
      REQUIRE(failed.get_future().wait_for(std::chrono::seconds{2}) ==
              std::future_status::ready);
    }
    if (fillBuffer) {
      writer.AppendRaw(payload, std::vector<uint8_t>(PAYLOAD_SIZE), 0);
      CHECK(writer.GetBufferFreeSpace() == 0);
    }
    writer.Stop();
    writer.SetFilename("retry.wpilog");
    writer.Resume();
    if (fillBuffer) {
      unblock.release();
      release.set_value();
      REQUIRE(WaitFor([&] { return writer.GetBufferFreeSpace() != 0; }));
    }
    writer.AppendInteger(entry, 42, 0);
    writer.SetMetadata(entry, "changed");
    writer.AppendInteger(entry, 43, 0);
  }
  CHECK(fs::exists(dirs.source / "first.wpilog"));
  CHECK_FALSE(fs::exists(dirs.dest / "first.wpilog"));
  auto buffer =
      wpi::util::MemoryBuffer::GetFile((dirs.source / "retry.wpilog").string());
  REQUIRE(buffer);
  wpi::log::DataLogReader reader{std::move(*buffer)};
  REQUIRE(reader.IsValid());
  std::string_view metadata;
  size_t payloadSize = 0;
  std::vector<int64_t> values;
  for (const auto& record : reader) {
    wpi::log::StartRecordData start;
    wpi::log::MetadataRecordData change;
    if (record.GetStartData(&start) && start.entry == entry) {
      metadata = start.metadata;
    } else if (record.GetSetMetadataData(&change)) {
      metadata = change.metadata;
    } else if (record.GetEntry() == payload) {
      payloadSize += record.GetSize();
    } else if (record.GetEntry() == entry) {
      int64_t value;
      REQUIRE(record.GetInteger(&value));
      CHECK(metadata == (value == 42 ? "original" : "changed"));
      values.push_back(value);
    }
  }
  CHECK(payloadSize == (fillBuffer ? PAYLOAD_SIZE : 0));
  CHECK(values == std::vector<int64_t>{42, 43});
}

TEST_CASE("DataLogBackgroundWriterTest RestartDuringWriteFailure",
          "[datalog][background-writer]") {
  SECTION("explicit flush") {
    CheckRestartDuringWriteFailure(false, false);
  }
  SECTION("restart drains a full retained buffer") {
    CheckRestartDuringWriteFailure(true, false);
  }
  SECTION("transfer must not copy a partial file or unblock writes") {
    CheckRestartDuringWriteFailure(false, true);
  }
}

TEST_CASE("DataLogBackgroundWriterTest LowSpaceResume",
          "[datalog][background-writer]") {
  // procfs reports zero available bytes without consuming disk space.
  wpi::log::DataLogBackgroundWriter writer{"/proc", "unused.wpilog", 30.0};
  writer.Resume();
  writer.Stop();
}
#endif
