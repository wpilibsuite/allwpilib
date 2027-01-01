// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/datalog/DataLogReaderThread.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <upb/mem/arena.h>

#include "wpi/datalog/DataLogReader.hpp"
#include "wpi/datalog/DataLogWriter.hpp"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/raw_ostream.hpp"

namespace {
struct EntryCallbackState {
  std::atomic_bool callbackCalled{false};
  std::atomic_bool foundByName{false};
  std::atomic_bool foundById{false};
  std::atomic_bool foundByIteration{false};
};

std::vector<uint8_t> MakeSchemaLog(std::span<const uint8_t> schema) {
  std::vector<uint8_t> output;
  {
    wpi::log::DataLogWriter writer{
        std::make_unique<wpi::util::raw_uvector_ostream>(output)};
    writer.AddSchema("proto:x", "proto:FileDescriptorProto", schema, 1);
    writer.Flush();
  }
  return output;
}

std::vector<uint8_t> MakeEntryLog() {
  std::vector<uint8_t> output;
  {
    wpi::log::DataLogWriter writer{
        std::make_unique<wpi::util::raw_uvector_ostream>(output)};
    writer.Start("entry", "double", {}, 1);
    writer.Flush();
  }
  return output;
}

bool WaitForDone(const wpi::log::DataLogReaderThread& thread,
                 std::chrono::steady_clock::duration timeout) {
  auto deadline = std::chrono::steady_clock::now() + timeout;
  while (!thread.IsDone() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  return thread.IsDone();
}
}  // namespace

TEST_CASE("DataLogReaderThreadTest MalformedProtobufDescriptor",
          "[datalog][reader-thread]") {
  const uint8_t invalidDescriptor[] = {0x80};
  auto output = MakeSchemaLog(invalidDescriptor);
  wpi::log::DataLogReaderThread thread{wpi::log::DataLogReader{
      wpi::util::MemoryBuffer::GetMemBufferCopy(output, "malformed-proto")}};
  REQUIRE(WaitForDone(thread, std::chrono::seconds{30}));
  CHECK(thread.GetProtobufDatabase().Find("x") == nullptr);
}

TEST_CASE("DataLogReaderThreadTest ReversedProtobufImports",
          "[datalog][reader-thread]") {
  auto readChain = [](bool reversed) {
    std::vector<uint8_t> output;
    wpi::log::DataLogWriter writer{
        std::make_unique<wpi::util::raw_uvector_ostream>(output)};
    for (int i = 0; i < 26; ++i) {
      char name = static_cast<char>(reversed ? 'Z' - i : 'A' + i);
      // FileDescriptorProto for an empty message named after its file.
      // Each file after A imports the preceding file.
      std::string descriptor = std::string{"\x0a\x01"} + name;
      if (name != 'A') {
        descriptor += "\x1a\x01";
        descriptor += static_cast<char>(name - 1);
      }
      descriptor += "\x22\x03\x0a\x01";
      descriptor += name;
      writer.AddSchema(std::string{"proto:"} + name,
                       "proto:FileDescriptorProto", descriptor);
    }
    writer.Flush();
    wpi::log::DataLogReaderThread thread{wpi::log::DataLogReader{
        wpi::util::MemoryBuffer::GetMemBufferCopy(output, "proto-chain")}};
    REQUIRE(WaitForDone(thread, std::chrono::seconds{2}));
    auto& db = thread.GetProtobufDatabase();
    REQUIRE(db.Find("Z"));
    return upb_Arena_SpaceAllocated(db.GetArena(), nullptr);
  };
  // Registration retries must not retain extra copies in the reader.
  auto ordered = readChain(false);
  auto reversed = readChain(true);
  CHECK(reversed == ordered);
}

TEST_CASE("DataLogReaderThreadTest SchemaSurvivesEntryIdReuse",
          "[datalog][reader-thread]") {
  std::vector<uint8_t> output;
  {
    wpi::log::DataLogWriter writer{
        std::make_unique<wpi::util::raw_uvector_ostream>(output)};
    int id = writer.Start("/.schema/struct:Point", "structschema");
    writer.AppendString(id, "double x", 1);
    writer.Finish(id);
    REQUIRE(writer.Start("/.schema/struct:Point", "string") == id);
    writer.AppendString(id, "other data", 2);
    writer.Flush();
  }
  wpi::log::DataLogReaderThread thread{wpi::log::DataLogReader{
      wpi::util::MemoryBuffer::GetMemBufferCopy(output, "reused-id")}};
  REQUIRE(WaitForDone(thread, std::chrono::seconds{2}));
  auto* desc = thread.GetStructDatabase().Find("Point");
  REQUIRE(desc);
  CHECK(desc->GetSchema() == "double x");
}

TEST_CASE("DataLogReaderThreadTest EntryCallbackCanQueryEntries",
          "[datalog][reader-thread]") {
  auto output = MakeEntryLog();
  auto state = std::make_shared<EntryCallbackState>();
  auto thread = std::make_unique<wpi::log::DataLogReaderThread>(
      wpi::log::DataLogReader{wpi::util::MemoryBuffer::GetMemBufferCopy(
          output, "callback-reentrancy")},
      [state](wpi::log::DataLogReaderThread& readerThread,
              const wpi::log::DataLogReaderEntry& entry) {
        state->foundByName = readerThread.GetEntry(entry.name) != nullptr;
        state->foundById = readerThread.GetEntry(entry.entry) != nullptr;
        readerThread.ForEachEntryName(
            [state](const wpi::log::DataLogReaderEntry& item) {
              if (item.name == "entry") {
                state->foundByIteration = true;
              }
            });
        state->callbackCalled = true;
      });

  if (!WaitForDone(*thread, std::chrono::seconds{30})) {
    thread.release();
    FAIL("entry callback deadlocked while querying entries");
  }
  CHECK(state->callbackCalled);
  CHECK(state->foundByName);
  CHECK(state->foundById);
  CHECK(state->foundByIteration);
}
