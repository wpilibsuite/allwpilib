// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "net/NetworkOutgoingQueue.hpp"

#include <stdint.h>

#include <deque>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../MockLogger.hpp"
#include "net/ClientImpl.hpp"
#include "net/Message.hpp"
#include "net/WireConnection.hpp"
#include "net/WireDecoder.hpp"
#include "wpi/nt/NetworkTableValue.hpp"
#include "wpi/util/raw_ostream.hpp"

namespace wpi::nt::net {
namespace {

class RecordingWireConnection : public WireConnection {
 public:
  unsigned int GetVersion() const override { return version; }
  void SendPing(uint64_t time) override { pings.emplace_back(time); }
  bool Ready() const override { return ready; }

  int WriteText(wpi::util::function_ref<void(wpi::util::raw_ostream& os)>
                    writer) override {
    std::string text;
    wpi::util::raw_string_ostream os{text};
    writer(os);
    textWrites.emplace_back(os.str());
    return PopReturn(&textWriteReturns);
  }

  int WriteBinary(wpi::util::function_ref<void(wpi::util::raw_ostream& os)>
                      writer) override {
    std::vector<uint8_t> binary;
    wpi::util::raw_uvector_ostream os{binary};
    writer(os);
    binaryWrites.emplace_back(std::move(binary));
    return PopReturn(&binaryWriteReturns);
  }

  int Flush() override {
    ++flushCount;
    return PopReturn(&flushReturns);
  }

  void SendText(wpi::util::function_ref<void(wpi::util::raw_ostream& os)>
                    writer) override {
    std::string text;
    wpi::util::raw_string_ostream os{text};
    writer(os);
    textSends.emplace_back(os.str());
  }

  void SendBinary(wpi::util::function_ref<void(wpi::util::raw_ostream& os)>
                      writer) override {
    std::vector<uint8_t> binary;
    wpi::util::raw_uvector_ostream os{binary};
    writer(os);
    binarySends.emplace_back(std::move(binary));
  }

  int64_t GetLastFlushTime() const override { return lastFlushTime; }
  uint64_t GetLastReceivedTime() const override { return lastReceivedTime; }

  void StopRead() override { readStopped = true; }
  void StartRead() override { readStopped = false; }

  void Disconnect(std::string_view reason) override {
    disconnectReason = std::string{reason};
  }

  int PopReturn(std::deque<int>* returns) {
    if (returns->empty()) {
      return 0;
    }
    int rv = returns->front();
    returns->pop_front();
    return rv;
  }

  unsigned int version = 0x0401;
  bool ready = true;
  bool readStopped = false;
  int64_t lastFlushTime = 0;
  uint64_t lastReceivedTime = 0;
  std::string disconnectReason;
  std::vector<uint64_t> pings;
  std::vector<std::string> textWrites;
  std::vector<std::vector<uint8_t>> binaryWrites;
  std::vector<std::string> textSends;
  std::vector<std::vector<uint8_t>> binarySends;
  std::deque<int> textWriteReturns;
  std::deque<int> binaryWriteReturns;
  std::deque<int> flushReturns;
  int flushCount = 0;
};

std::pair<int, Value> DecodeBinary(std::span<const uint8_t> data,
                                   int64_t localTimeOffset = 0) {
  int id = 0;
  Value value;
  std::string error;
  bool decoded = WireDecodeBinary(&data, &id, &value, &error, localTimeOffset);
  UNSCOPED_INFO(error);
  CHECK(decoded);
  CHECK(data.empty());
  return {id, value};
}

ClientMessage Publish(int pubuid, std::string_view name) {
  using namespace std::literals;
  return ClientMessage{PublishMsg{
      pubuid, std::string{name}, "double"s, wpi::util::json::object(), {}}};
}

}  // namespace

TEST_CASE("NetworkOutgoingQueueTest UpdatePeriodCalcUsesGcdAndMinimum",
          "[ntcore][network-outgoing-queue]") {
  CHECK(UpdatePeriodCalc(UINT32_MAX, 100) == 100u);
  CHECK(UpdatePeriodCalc(100, 40) == 20u);
  CHECK(UpdatePeriodCalc(6, 4) == MIN_PERIOD_MS);
}

TEST_CASE("ClientImpl replays existing publishers on a new connection",
          "[ntcore][client]") {
  RecordingWireConnection wire;
  wpi::MockLogger logger;
  bool synchronized = false;
  ClientImpl client{0,
                    wire,
                    false,
                    logger,
                    [&](int64_t, int64_t, bool valid) { synchronized = valid; },
                    [](uint32_t) {}};
  size_t count = 0;
  size_t size = 0;
  SECTION("Replay large publishes in bounded batches") {
    count = 3;
    size = 1'500'000;
  }
  SECTION("Allow a group that fits in the budget on the wire") {
    count = 10;
    size = 300'000;
  }
  CAPTURE(count, size);
  // NetworkClient::WsConnected delivers all initial publishes before the
  // first RTT response.
  std::vector<ClientMessage> messages;
  for (size_t i = 1; i <= count; ++i) {
    messages.emplace_back(ClientMessage{PublishMsg{
        static_cast<int>(i),
        "data/" + std::to_string(i),
        "raw",
        wpi::util::json::object("description", std::string(size, 'x')),
        {}}});
  }
  client.HandleLocal(messages);
  CHECK_FALSE(client.CanReadLocal());
  CHECK(wire.disconnectReason.empty());
  client.SendInitial();
  REQUIRE(wire.binarySends.size() == 1);
  client.ProcessIncomingBinary(1, wire.binarySends[0]);
  REQUIRE(synchronized);
  wire.ready = false;
  client.SendOutgoing(50, false);
  CHECK(wire.textWrites.empty());
  CHECK_FALSE(client.CanReadLocal());
  wire.ready = true;
  for (int t = 100; t <= 600; t += 100) {
    client.SendOutgoing(t, false);
    CHECK(wire.GetOutgoingSize() <= WireConnection::MAX_OUTGOING_BYTES);
  }
  CHECK(client.CanReadLocal());
  CHECK(wire.disconnectReason.empty());
  REQUIRE(wire.textWrites.size() == count);
  for (size_t i = 0; i < count; ++i) {
    const auto& frame = wire.textWrites[i];
    CHECK(frame.size() + 2 < 2 * 1024 * 1024);
    CHECK(frame.contains("\"pubuid\":" + std::to_string(i + 1)));
  }
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE("ClientImpl rejects overflowing RTT timestamps", "[ntcore][client]") {
  RecordingWireConnection wire;
  wpi::MockLogger logger;
  int timeSyncUpdates = 0;
  ClientImpl client{0,
                    wire,
                    false,
                    logger,
                    [&](int64_t, int64_t, bool) { ++timeSyncUpdates; },
                    [](uint32_t) {}};
  std::vector<uint8_t> encoded;
  wpi::util::raw_uvector_ostream os{encoded};
  WireEncodeBinary(os, -1, 1,
                   Value::MakeInteger((std::numeric_limits<int64_t>::min)()));

  client.ProcessIncomingBinary(0, encoded);

  CHECK(timeSyncUpdates == 0);
}

TEST_CASE("NetworkOutgoingQueueTest CalculatePeriodUsesGcdAndMinimum",
          "[ntcore][network-outgoing-queue]") {
  std::vector<uint32_t> periods{100, 40, 60};
  CHECK(CalculatePeriod(periods, [](uint32_t period) { return period; }) ==
        20u);

  periods = {2, 4};
  CHECK(CalculatePeriod(periods, [](uint32_t period) { return period; }) ==
        MIN_PERIOD_MS);
}

TEST_CASE(
    "NetworkOutgoingQueueTest RemoteTextMessageWaitsForReadyAndMinimumPeriod",
    "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};

  queue.SendMessage(5, Publish(5, "test"));

  queue.SendOutgoing(4, false);
  CHECK(wire.textWrites.empty());

  wire.ready = false;
  queue.SendOutgoing(5, false);
  CHECK(wire.textWrites.empty());

  wire.ready = true;
  queue.SendOutgoing(5, false);
  REQUIRE(wire.textWrites.size() == 1u);
  CHECK(wire.textWrites[0] ==
        "{\"method\":\"publish\",\"params\":{\"name\":\"test\","
        "\"properties\":{},\"pubuid\":5,\"type\":\"double\"}}");
  CHECK(wire.flushCount == 1);

  queue.SendOutgoing(10, false);
  CHECK(wire.textWrites.size() == 1u);
}

TEST_CASE("NetworkOutgoingQueueTest FlushWaitsForMinimumPeriod",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};

  queue.SendMessage(1, Publish(1, "first"));
  queue.SendOutgoing(5, false);
  REQUIRE(wire.textWrites.size() == 1u);

  queue.SendMessage(2, Publish(2, "second"));
  queue.SendOutgoing(6, true);
  REQUIRE(wire.textWrites.size() == 1u);

  queue.SendOutgoing(10, true);
  REQUIRE(wire.textWrites.size() == 2u);
  CHECK(wire.textWrites[1] ==
        "{\"method\":\"publish\",\"params\":{\"name\":\"second\","
        "\"properties\":{},\"pubuid\":2,\"type\":\"double\"}}");
}

TEST_CASE("NetworkOutgoingQueueTest NormalValueKeepsOnlyNewestQueuedTimestamp",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(7, Value::MakeDouble(1.0, 100'000), ValueSendMode::NORMAL);
  queue.SendValue(7, Value::MakeDouble(2.0, 200'000), ValueSendMode::NORMAL);
  queue.SendValue(7, Value::MakeDouble(3.0, 150'000), ValueSendMode::NORMAL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 1u);
  auto [id, value] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id == 7);
  CHECK(value.time() == 200'000);
  CHECK(value.GetDouble() == 2.0);
}

TEST_CASE("NetworkOutgoingQueueTest NormalValueShrinkUpdatesTotalSize",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(1, Value::MakeString(std::string(900 * 1024, 'x'), 10),
                  ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeDouble(1.0, 20), ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeDouble(2.0, 30), ValueSendMode::ALL);
  queue.SendValue(1, Value::MakeDouble(3.0, 40), ValueSendMode::ALL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 3u);

  auto [id0, value0] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id0 == 1);
  CHECK(value0.GetDouble() == 1.0);

  auto [id1, value1] = DecodeBinary(wire.binaryWrites[1]);
  CHECK(id1 == 1);
  CHECK(value1.GetDouble() == 2.0);

  auto [id2, value2] = DecodeBinary(wire.binaryWrites[2]);
  CHECK(id2 == 1);
  CHECK(value2.GetDouble() == 3.0);
}

TEST_CASE(
    "NetworkOutgoingQueueTest "
    "NormalValueShrinkBelowBackpressureUpdatesTotalSize",
    "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(
      1, Value::MakeRaw(std::vector<uint8_t>(1100 * 1024, 'x'), 10'000),
      ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'y'), 20'000),
                  ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'z'), 30'000),
                  ValueSendMode::ALL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'w'), 40'000),
                  ValueSendMode::ALL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 3u);

  auto [id0, value0] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id0 == 1);
  CHECK(value0.time() == 20'000);
  CHECK(value0.GetRaw().size() == 32u);

  auto [id1, value1] = DecodeBinary(wire.binaryWrites[1]);
  CHECK(id1 == 1);
  CHECK(value1.time() == 30'000);
  CHECK(value1.GetRaw().size() == 32u);

  auto [id2, value2] = DecodeBinary(wire.binaryWrites[2]);
  CHECK(id2 == 1);
  CHECK(value2.time() == 40'000);
  CHECK(value2.GetRaw().size() == 32u);
}

TEST_CASE("NetworkOutgoingQueueTest NormalValueGrowThenDrainClearsTotalSize",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'x'), 10'000),
                  ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(4096, 'y'), 20'000),
                  ValueSendMode::NORMAL);
  queue.SendOutgoing(5, true);

  wire.binaryWrites.clear();

  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'z'), 30'000),
                  ValueSendMode::ALL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'w'), 40'000),
                  ValueSendMode::ALL);
  queue.SendOutgoing(10, true);

  REQUIRE(wire.binaryWrites.size() == 2u);

  auto [id0, value0] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id0 == 1);
  CHECK(value0.time() == 30'000);
  CHECK(value0.GetRaw().size() == 32u);

  auto [id1, value1] = DecodeBinary(wire.binaryWrites[1]);
  CHECK(id1 == 1);
  CHECK(value1.time() == 40'000);
  CHECK(value1.GetRaw().size() == 32u);
}

TEST_CASE(
    "NetworkOutgoingQueueTest NormalValueGrowAcrossBackpressureLimitCoalesces",
    "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'x'), 10'000),
                  ValueSendMode::NORMAL);
  queue.SendValue(
      1, Value::MakeRaw(std::vector<uint8_t>(1024 * 1024, 'y'), 20'000),
      ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(64, 'z'), 30'000),
                  ValueSendMode::ALL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 1u);

  auto [id, value] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id == 1);
  CHECK(value.time() == 30'000);
  CHECK(value.GetRaw().size() == 64u);
}

TEST_CASE("NetworkOutgoingQueueTest OlderNormalValueDoesNotChangeTotalSize",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(
      1, Value::MakeRaw(std::vector<uint8_t>(1100 * 1024, 'x'), 20'000),
      ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(32, 'y'), 10'000),
                  ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(64, 'z'), 30'000),
                  ValueSendMode::ALL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 1u);

  auto [id, value] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id == 1);
  CHECK(value.time() == 30'000);
  CHECK(value.GetRaw().size() == 64u);
}

TEST_CASE("NetworkOutgoingQueueTest NormalValueReplacesAfterPeriodChange",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SetPeriod(1, 100);
  queue.SendValue(1, Value::MakeDouble(1.0, 10'000), ValueSendMode::NORMAL);

  queue.SetPeriod(2, 50);
  queue.SendValue(2, Value::MakeDouble(2.0, 20'000), ValueSendMode::NORMAL);

  queue.SetPeriod(1, 50);
  queue.SendValue(1, Value::MakeDouble(3.0, 30'000), ValueSendMode::NORMAL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 2u);
  auto [id0, value0] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id0 == 2);
  CHECK(value0.GetDouble() == 2.0);

  auto [id1, value1] = DecodeBinary(wire.binaryWrites[1]);
  CHECK(id1 == 1);
  CHECK(value1.time() == 30'000);
  CHECK(value1.GetDouble() == 3.0);
}

TEST_CASE(
    "NetworkOutgoingQueueTest NormalValueReplacesLastValueAfterPeriodChange",
    "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SetPeriod(1, 100);
  queue.SendValue(1, Value::MakeDouble(1.0, 10'000), ValueSendMode::ALL);
  queue.SendValue(1, Value::MakeDouble(2.0, 20'000), ValueSendMode::ALL);

  queue.SetPeriod(2, 50);
  queue.SendValue(2, Value::MakeDouble(4.0, 40'000), ValueSendMode::NORMAL);

  queue.SetPeriod(1, 50);
  queue.SendValue(1, Value::MakeDouble(3.0, 30'000), ValueSendMode::NORMAL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 3u);
  auto [id0, value0] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id0 == 2);
  CHECK(value0.GetDouble() == 4.0);

  auto [id1, value1] = DecodeBinary(wire.binaryWrites[1]);
  CHECK(id1 == 1);
  CHECK(value1.time() == 10'000);
  CHECK(value1.GetDouble() == 1.0);

  auto [id2, value2] = DecodeBinary(wire.binaryWrites[2]);
  CHECK(id2 == 1);
  CHECK(value2.time() == 30'000);
  CHECK(value2.GetDouble() == 3.0);
}

TEST_CASE(
    "NetworkOutgoingQueueTest PeriodChangeMovesMixedMessagesInStableOrder",
    "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};

  queue.SetPeriod(1, 100);
  queue.SendMessage(1, Publish(1, "first"));
  queue.SendValue(1, Value::MakeDouble(1.0, 10'000), ValueSendMode::ALL);
  queue.SendMessage(1, Publish(1, "second"));

  queue.SetPeriod(2, 50);
  queue.SendMessage(2, Publish(2, "dest"));

  queue.SetPeriod(1, 50);
  queue.SendValue(1, Value::MakeDouble(2.0, 20'000), ValueSendMode::NORMAL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.textWrites.size() == 3u);
  CHECK(wire.textWrites[0] ==
        "{\"method\":\"publish\",\"params\":{\"name\":\"dest\","
        "\"properties\":{},\"pubuid\":2,\"type\":\"double\"}}");
  CHECK(wire.textWrites[1] ==
        "{\"method\":\"publish\",\"params\":{\"name\":\"first\","
        "\"properties\":{},\"pubuid\":1,\"type\":\"double\"}}");
  CHECK(wire.textWrites[2] ==
        "{\"method\":\"publish\",\"params\":{\"name\":\"second\","
        "\"properties\":{},\"pubuid\":1,\"type\":\"double\"}}");

  REQUIRE(wire.binaryWrites.size() == 2u);
  auto [initialId, initialValue] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(initialId == 1);
  CHECK(initialValue.time() == 10'000);
  CHECK(initialValue.GetDouble() == 1.0);
  auto [id, value] = DecodeBinary(wire.binaryWrites[1]);
  CHECK(id == 1);
  CHECK(value.time() == 20'000);
  CHECK(value.GetDouble() == 2.0);
}

TEST_CASE("NetworkOutgoingQueueTest SendAllValuesAppendBelowBackpressureLimit",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(1, Value::MakeDouble(1.0, 10), ValueSendMode::ALL);
  queue.SendValue(1, Value::MakeDouble(2.0, 20), ValueSendMode::ALL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 2u);
  auto [id0, value0] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id0 == 1);
  CHECK(value0.GetDouble() == 1.0);

  auto [id1, value1] = DecodeBinary(wire.binaryWrites[1]);
  CHECK(id1 == 1);
  CHECK(value1.GetDouble() == 2.0);
}

TEST_CASE(
    "NetworkOutgoingQueueTest SendAllValuesCoalesceAfterBackpressureLimit",
    "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(1, Value::MakeString(std::string(1024 * 1024, 'x'), 10),
                  ValueSendMode::ALL);
  queue.SendValue(1, Value::MakeString(std::string(1024 * 1024, 'y'), 20),
                  ValueSendMode::ALL);
  queue.SendValue(1, Value::MakeDouble(3.0, 30), ValueSendMode::ALL);

  queue.SendOutgoing(5, true);

  REQUIRE(wire.binaryWrites.size() == 1u);
  auto [id, value] = DecodeBinary(wire.binaryWrites[0]);
  CHECK(id == 1);
  CHECK(value.GetDouble() == 3.0);
}

TEST_CASE(
    "NetworkOutgoingQueueTest PartialWriteRetainsUnsentValueForReplacement",
    "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  wire.binaryWriteReturns = {0, 1};
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(1, Value::MakeDouble(1.0, 10), ValueSendMode::NORMAL);
  queue.SendValue(2, Value::MakeDouble(2.0, 20), ValueSendMode::NORMAL);

  queue.SendOutgoing(5, true);
  REQUIRE(wire.binaryWrites.size() == 2u);

  queue.SendValue(2, Value::MakeDouble(3.0, 30'000), ValueSendMode::NORMAL);
  queue.SendOutgoing(10, true);

  REQUIRE(wire.binaryWrites.size() == 3u);
  auto [id, value] = DecodeBinary(wire.binaryWrites[2]);
  CHECK(id == 2);
  CHECK(value.time() == 30'000);
  CHECK(value.GetDouble() == 3.0);
}

TEST_CASE("NetworkOutgoingQueueTest FlushBackpressureRetainsLastUnsentValue",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  wire.flushReturns = {1};
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  queue.SendValue(1, Value::MakeDouble(1.0, 10), ValueSendMode::NORMAL);
  queue.SendValue(2, Value::MakeDouble(2.0, 20), ValueSendMode::NORMAL);

  queue.SendOutgoing(5, true);
  REQUIRE(wire.binaryWrites.size() == 2u);

  queue.SendOutgoing(10, true);

  REQUIRE(wire.binaryWrites.size() == 3u);
  auto [id, value] = DecodeBinary(wire.binaryWrites[2]);
  CHECK(id == 2);
  CHECK(value.GetDouble() == 2.0);
}

TEST_CASE("NetworkOutgoingQueueTest ClientImmediateValueAppliesTimeOffset",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};
  queue.SetTimeOffset(5'000);

  queue.SendValue(3, Value::MakeDouble(1.0, 10'000), ValueSendMode::IMM);

  REQUIRE(wire.binarySends.size() == 1u);
  auto [id, value] = DecodeBinary(wire.binarySends[0], -5'000);
  CHECK(id == 3);
  CHECK(value.time() == 10'000);
  CHECK(value.server_time() == 15'000);
  CHECK(value.GetDouble() == 1.0);
}

TEST_CASE("NetworkOutgoingQueueTest LocalQueueSendsImmediately",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, true};

  queue.SendMessage(5, Publish(5, "local"));
  queue.SendValue(5, Value::MakeDouble(1.0, 10), ValueSendMode::NORMAL);
  queue.SendOutgoing(5, true);

  REQUIRE(wire.textSends.size() == 1u);
  CHECK(wire.textSends[0] ==
        "{\"method\":\"publish\",\"params\":{\"name\":\"local\","
        "\"properties\":{},\"pubuid\":5,\"type\":\"double\"}}");
  REQUIRE(wire.binarySends.size() == 1u);
  CHECK(wire.textWrites.empty());
  CHECK(wire.binaryWrites.empty());
}

TEST_CASE("NetworkOutgoingQueueTest PeriodChangeDoesNotMergeReusedIdValues",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};

  // The old topic has reverted to the default queue after unsubscribe.
  queue.SendValue(1, Value::MakeDouble(1.0, 10'000), ValueSendMode::NORMAL);
  queue.SendMessage(1, UnannounceMsg{"old", 1});
  queue.EraseId(1);

  // Publish the new topic, then subscribe before either topic has drained.
  queue.SendMessage(
      1, AnnounceMsg{"new", 1, "double", 2, wpi::util::json::object()});
  queue.SetPeriod(1, 20);
  queue.SendValue(1, Value::MakeDouble(2.0, 20'000), ValueSendMode::NORMAL);
  queue.SendValue(1, Value::MakeDouble(3.0, 30'000), ValueSendMode::NORMAL);
  queue.SendOutgoing(100, false);

  REQUIRE(wire.binaryWrites.size() == 2);
  CHECK(DecodeBinary(wire.binaryWrites[0]).second.GetDouble() == 1.0);
  CHECK(DecodeBinary(wire.binaryWrites[1]).second.GetDouble() == 3.0);
}

TEST_CASE("NetworkOutgoingQueueTest PeriodChangePreservesOtherValuePositions",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};
  queue.SendValue(1, Value::MakeDouble(1.0, 10'000), ValueSendMode::NORMAL);
  queue.SendValue(2, Value::MakeDouble(2.0, 20'000), ValueSendMode::NORMAL);
  queue.SetPeriod(1, 20);
  queue.SendValue(2, Value::MakeDouble(3.0, 30'000), ValueSendMode::NORMAL);
  queue.SendOutgoing(100, false);

  REQUIRE(wire.binaryWrites.size() == 2);
  for (auto&& data : wire.binaryWrites) {
    auto [id, value] = DecodeBinary(data);
    CHECK(value.GetDouble() == (id == 1 ? 1.0 : 3.0));
  }
}

TEST_CASE("NetworkOutgoingQueueTest ReuseAfterPartialWriteUsesDefaultPeriod",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};
  queue.SetPeriod(1, 1000);
  queue.SendValue(1, Value::MakeDouble(1.0, 10'000), ValueSendMode::NORMAL);
  queue.SendMessage(1, UnannounceMsg{"old", 1});
  queue.EraseId(1);

  // Accept the value but leave the unannounce queued.
  wire.textWriteReturns = {1};
  queue.SendOutgoing(5, false);
  REQUIRE(wire.textWrites.size() == 1);
  CHECK(wire.textWrites[0].contains("\"unannounce\""));

  // A publish reply has no subscription to explicitly set its period.
  queue.SendMessage(
      1, AnnounceMsg{"new", 1, "double", 2, wpi::util::json::object()});
  queue.SendOutgoing(10, false);
  REQUIRE(wire.textWrites.size() == 3);
  CHECK(wire.textWrites[1] == wire.textWrites[0]);
  CHECK(wire.textWrites[2].contains("\"new\""));

  queue.SendMessage(1, UnannounceMsg{"new", 1});
  queue.EraseId(1);
  queue.SendOutgoing(110, false);
  REQUIRE(wire.textWrites.size() == 4);
  CHECK(wire.textWrites.back().contains("\"unannounce\""));
}

TEST_CASE("NetworkOutgoingQueueTest ReusedPublisherIdKeepsUnpublishFirst",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};
  queue.SetPeriod(1, 1000);
  queue.SendMessage(1, Publish(1, "old"));
  queue.SendOutgoing(5, false);

  queue.SendMessage(1, UnpublishMsg{1});
  queue.EraseId(1);
  queue.SetPeriod(1, 20);
  queue.SendMessage(1, Publish(1, "new"));
  queue.SendOutgoing(25, false);
  REQUIRE(wire.textWrites.size() == 3);
  CHECK(wire.textWrites[1].contains("\"unpublish\""));
  CHECK(wire.textWrites[2].contains("\"new\""));
}

TEST_CASE("NetworkOutgoingQueueTest ChargesControlPayloadUntilSent",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};
  queue.SendMessage(1, Publish(1, "first"));
  std::string name(8192, 'x');
  queue.SendMessage(2, SubscribeMsg{2, {name, name}, {}});
  CHECK(wire.GetOutgoingSize() >= 2 * name.size());

  wire.flushReturns = {1};
  queue.SendOutgoing(5, true);
  CHECK(wire.GetOutgoingSize() >= 2 * name.size());
  queue.SendOutgoing(10, true);
  CHECK(wire.GetOutgoingSize() == 0);
  REQUIRE(wire.textWrites.size() == 3);
  CHECK(wire.textWrites[1] == wire.textWrites[2]);
  CHECK(wire.disconnectReason.empty());
}

TEST_CASE("NetworkOutgoingQueueTest LargeIntegerArrayFitsInWireFormat",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};
  constexpr auto COUNT = WireConnection::MAX_OUTGOING_BYTES / sizeof(int64_t);
  auto large = Value::MakeIntegerArray(std::vector<int64_t>(COUNT, 2), 20'000);
  REQUIRE(large.size() >= WireConnection::MAX_OUTGOING_BYTES);
  queue.SendValue(7, large, ValueSendMode::NORMAL);
  REQUIRE(wire.disconnectReason.empty());
  auto charged = wire.GetOutgoingSize();
  CHECK(charged < 2 * 1024 * 1024);

  // Retrying a partial write must preserve both the data and its timestamp.
  wire.flushReturns = {1};
  queue.SendOutgoing(5, true);
  CHECK(wire.GetOutgoingSize() == charged);
  queue.SendValue(7, Value::MakeIntegerArray({1}, 10'000),
                  ValueSendMode::NORMAL);
  queue.SendOutgoing(10, true);
  REQUIRE(wire.binaryWrites.size() == 2);
  CHECK(wire.binaryWrites[0] == wire.binaryWrites[1]);
  auto [id, value] = DecodeBinary(wire.binaryWrites.back());
  CHECK(id == 7);
  CHECK(value.time() == large.time());
  CHECK(value == large);
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE("NetworkOutgoingQueueTest CoalesceLargeAndSmallValues",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};
  auto small = Value::MakeIntegerArray({1}, 10'000);
  auto large = Value::MakeIntegerArray(std::vector<int64_t>(524288, 2), 20'000);
  queue.SendValue(7, small, ValueSendMode::NORMAL);
  auto charged = wire.GetOutgoingSize();
  queue.SendValue(7, large, ValueSendMode::NORMAL);
  REQUIRE(wire.disconnectReason.empty());
  CHECK(wire.GetOutgoingSize() > charged);
  small.SetTime(30'000);
  queue.SendValue(7, small, ValueSendMode::NORMAL);
  CHECK(wire.GetOutgoingSize() == charged);
  queue.SendOutgoing(5, true);
  REQUIRE(wire.binaryWrites.size() == 1);
  CHECK(DecodeBinary(wire.binaryWrites[0]).second == small);
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE("NetworkOutgoingQueueTest ReplacementSharesBudgetWithImmediateWrites",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, false};
  auto value = Value::MakeRaw(std::vector<uint8_t>(1024, 0), 10);
  queue.SendValue(1, value, ValueSendMode::NORMAL);
  auto remaining = WireConnection::MAX_OUTGOING_BYTES - wire.GetOutgoingSize();
  REQUIRE(wire.ReserveOutgoing(remaining));
  queue.SendValue(1, value, ValueSendMode::NORMAL);
  CHECK(wire.disconnectReason.empty());
  queue.SendValue(1, Value::MakeRaw(std::vector<uint8_t>(1025, 0), 20),
                  ValueSendMode::NORMAL);
  CHECK_FALSE(wire.disconnectReason.empty());
  wire.ReleaseOutgoing(remaining);
  auto afterDisconnect = wire.GetOutgoingSize();
  queue.SendMessage(1, UnannounceMsg{"topic", 1});
  queue.SendOutgoing(100, true);
  CHECK(wire.GetOutgoingSize() == afterDisconnect);
  CHECK(wire.textWrites.empty());
  CHECK(wire.binaryWrites.empty());
}

TEST_CASE("NetworkOutgoingQueueTest PropertiesEndValueCoalescing",
          "[ntcore][network-outgoing-queue]") {
  bool loopback = false;
  SECTION("remote") {}
  SECTION("loopback") {
    loopback = true;
  }
  auto check = [&]<typename MessageType>(MessageType control) {
    RecordingWireConnection wire;
    NetworkOutgoingQueue<MessageType> queue{wire, loopback};
    if (loopback) {
      queue.QueueValue(7, Value::MakeDouble(0, 1'000));
    }
    queue.SendValue(7, Value::MakeDouble(1, 10'000), ValueSendMode::NORMAL);
    queue.SendMessage(7, std::move(control));
    queue.SendValue(7, Value::MakeDouble(2, 20'000), ValueSendMode::NORMAL);
    queue.SendValue(7, Value::MakeDouble(3, 30'000), ValueSendMode::NORMAL);
    queue.SendOutgoing(100, false);
    REQUIRE(wire.textWrites.size() == 1);
    REQUIRE(wire.binaryWrites.size() == (loopback ? 3u : 2u));
    auto before = DecodeBinary(wire.binaryWrites[wire.binaryWrites.size() - 2]);
    auto after = DecodeBinary(wire.binaryWrites.back());
    CHECK(before.first == 7);
    CHECK(before.second.GetDouble() == 1);
    CHECK(after.first == 7);
    CHECK(after.second.GetDouble() == 3);
    CHECK(wire.GetOutgoingSize() == 0);
  };
  check(ServerMessage{PropertiesUpdateMsg{
      "data", wpi::util::json::object("cached", true), false}});
  check(ClientMessage{
      SetPropertiesMsg{"data", wpi::util::json::object("cached", true)}});
}

TEST_CASE("NetworkOutgoingQueueTest LoopbackQueueRetriesImmediately",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, true};
  queue.SetPeriod(1, 5000);
  queue.QueueValue(1, Value::MakeDouble(1, 10'000));
  queue.SendOutgoing(100, false);
  REQUIRE(wire.binaryWrites.size() == 1);
  queue.QueueValue(1, Value::MakeDouble(2, 20'000));
  wire.ready = false;
  queue.SendOutgoing(101, false);
  CHECK(wire.binaryWrites.size() == 1);
  wire.ready = true;
  queue.SendOutgoing(102, false);
  REQUIRE(wire.binaryWrites.size() == 2);
  CHECK(DecodeBinary(wire.binaryWrites.back()).second.GetDouble() == 2);
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE("NetworkOutgoingQueueTest LoopbackInitialControlsAreRetryable",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ServerMessage> queue{wire, true};
  wire.ready = false;
  constexpr size_t BUSY = 64 * 1024;
  REQUIRE(wire.ReserveOutgoing(BUSY));
  CHECK(queue.SendMessage(
      1, AnnounceMsg{"data", 1, "raw", {}, wpi::util::json::object()},
      WireConnection::MAX_OUTGOING_BYTES / 2));
  CHECK(wire.textSends.empty());
  wire.ReleaseOutgoing(BUSY);
  queue.Drain();
  CHECK(wire.textWrites.empty());
  wire.ready = true;
  queue.Drain();
  REQUIRE(wire.textWrites.size() == 1);
  CHECK(wire.GetOutgoingSize() == 0);
}

}  // namespace wpi::nt::net
