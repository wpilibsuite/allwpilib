// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "net/NetworkOutgoingQueue.hpp"

#include <stdint.h>

#include <deque>
#include <future>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../MockLogger.hpp"
#include "../TimeSyncTestPeer.hpp"
#include "MockMessageHandler.hpp"
#include "ProtocolVersions.hpp"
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
  bool decoded =
      WireDecodeBinary(&data, &id, &value, &error, localTimeOffset, NT_4_1);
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

TEST_CASE("ClientImpl rejects overflowing RTT timestamps", "[ntcore][client]") {
  RecordingWireConnection wire;
  wpi::MockLogger logger;
  wpi::net::EventLoopRunner loopRunner;
  int timeSyncUpdates = 0;
  ClientImpl client{0,
                    *loopRunner.GetLoop(),
                    wire,
                    {},
                    false,
                    logger,
                    [&](int64_t, int64_t, bool) { ++timeSyncUpdates; },
                    [](uint32_t) {}};
  std::vector<uint8_t> encoded;
  wpi::util::raw_uvector_ostream os{encoded};
  WireEncodeBinary(os, -1, 1,
                   Value::MakeInteger((std::numeric_limits<int64_t>::min)()),
                   NT_4_1);

  client.ProcessIncomingBinary(0, encoded);

  CHECK(timeSyncUpdates == 0);
}

TEST_CASE("NT 4.0 uses subsequent RTT replies for keepalive",
          "[ntcore][client]") {
  RecordingWireConnection wire;
  wire.version = NT_4_0;
  wpi::util::Logger logger;
  wpi::net::EventLoopRunner loop;
  int updates = 0;
  ClientImpl client{0,
                    *loop.GetLoop(),
                    wire,
                    {},
                    false,
                    logger,
                    [&](int64_t, int64_t, bool) { ++updates; },
                    [](uint32_t) {}};
  for (int i = 0; i < 2; ++i) {
    REQUIRE(wire.binarySends.size() == static_cast<size_t>(i + 1));
    auto [id, ping] = DecodeBinary(wire.binarySends.back());
    REQUIRE(id == -1);
    std::vector<uint8_t> response;
    wpi::util::raw_uvector_ostream os{response};
    WireEncodeBinary(os, -1, ping.GetInteger(), ping, NT_4_0);
    client.ProcessIncomingBinary(i * 3000 + 1, response);
    client.SendOutgoing((i + 1) * 3000, false);
    CHECK(wire.disconnectReason.empty());
  }
  CHECK(updates == 1);
  client.SendOutgoing(9000, false);
  CHECK(wire.disconnectReason == "connection timed out");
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

  REQUIRE(wire.binaryWrites.size() == 1u);
  auto [id, value] = DecodeBinary(wire.binaryWrites[0]);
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

TEST_CASE("Client clock adjustments stay in the wire timestamp range",
          "[ntcore][network-outgoing-queue]") {
  constexpr auto MAX_TIME = (std::numeric_limits<int64_t>::max)();
  constexpr auto MIN_TIME = (std::numeric_limits<int64_t>::min)();
  auto [time, offset, expected] =
      GENERATE_COPY(Catch::Generators::table<int64_t, int64_t, int64_t>(
          {{MAX_TIME, 1, MAX_TIME},
           {MIN_TIME, -1, MIN_TIME},
           {0, 123, 0},
           {1, -1, 1}}));
  RecordingWireConnection wire;
  wire.version = NT_4_2;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};
  queue.SetTimeOffset(offset);
  auto value = Value::MakeInteger(7);
  value.SetTime(time);
  queue.SendValue(3, value, ValueSendMode::IMM);
  REQUIRE(wire.binarySends.size() == 1u);
  std::span<const uint8_t> input{wire.binarySends[0]};
  int id;
  Value received;
  std::string error;
  REQUIRE(WireDecodeBinary(&input, &id, &received, &error, 0, NT_4_2));
  CHECK(received.server_time() == expected);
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

TEST_CASE("ClientImpl destroys pending time sync on network loop",
          "[ntcore][client]") {
  using namespace std::chrono_literals;
  TimeSyncTestPeer peer;
  RecordingWireConnection wire;
  wire.version = NT_4_2;
  wpi::util::Logger logger;
  wpi::net::EventLoopRunner loop;
  std::unique_ptr<ClientImpl> client;
  int updates = 0;
  loop.ExecSync([&](auto& ntLoop) {
    client = std::make_unique<ClientImpl>(
        0, ntLoop, wire,
        ConnectionInfo{"", "127.0.0.1", peer.GetPort(), "127.0.0.1"}, false,
        logger, [&](int64_t, int64_t, bool) { ++updates; }, [](uint32_t) {});
  });

  std::promise<void> blocked;
  std::promise<void> release;
  auto resume = release.get_future();
  std::promise<void> destroyed;
  auto done = destroyed.get_future();
  loop.ExecAsync([&](auto&) {
    blocked.set_value();
    resume.wait();
    client.reset();
    destroyed.set_value();
  });
  blocked.get_future().wait();
  auto packet = peer.Receive(3s);
  if (packet) {
    auto ping = wpi::util::UnpackStruct<wpi::tsp::TspPing>(packet->data);
    wpi::tsp::TspPong pong{ping, ping.client_time, ping.client_time};
    pong.message_id = 2;
    std::array<uint8_t, 26> data;
    wpi::util::PackStruct(data, pong);
    peer.Send(data, reinterpret_cast<const sockaddr&>(packet->sender));
    // Let the UDP loop process a reply while the NT loop is blocked.
    std::this_thread::sleep_for(100ms);
  }
  release.set_value();
  REQUIRE(packet);
  REQUIRE(done.wait_for(3s) == std::future_status::ready);
  loop.ExecSync([](auto&) {});
  CHECK(updates == 0);
}

TEST_CASE("ClientImpl reports half the UDP round-trip time in nanoseconds",
          "[ntcore][client]") {
  using namespace std::chrono_literals;
  TimeSyncTestPeer peer;
  RecordingWireConnection wire;
  wire.version = NT_4_2;
  wpi::util::Logger logger;
  wpi::net::EventLoopRunner loop;
  std::unique_ptr<ClientImpl> client;
  std::promise<std::pair<int64_t, int64_t>> update;
  auto result = update.get_future();
  loop.ExecSync([&](auto& ntLoop) {
    client = std::make_unique<ClientImpl>(
        0, ntLoop, wire,
        ConnectionInfo{"", "127.0.0.1", peer.GetPort(), "127.0.0.1"}, false,
        logger,
        [&](int64_t offset, int64_t rtt2, bool) {
          update.set_value({offset, rtt2});
        },
        [](uint32_t) {});
  });
  auto packet = peer.Receive(3s);
  if (packet) {
    auto ping = wpi::util::UnpackStruct<wpi::tsp::TspPing>(packet->data);
    wpi::tsp::TspPong pong{ping, ping.client_time + 1'000'000'123,
                           ping.client_time + 1'000'000'123};
    pong.message_id = 2;
    std::array<uint8_t, 26> data;
    wpi::util::PackStruct(data, pong);
    std::this_thread::sleep_for(10ms);
    peer.Send(data, reinterpret_cast<const sockaddr&>(packet->sender));
  }
  auto ready = result.wait_for(3s);
  loop.ExecSync([&](auto&) { client.reset(); });
  REQUIRE(packet);
  REQUIRE(ready == std::future_status::ready);
  auto [offset, rtt2] = result.get();
  CHECK(rtt2 > 0);
  // Preserve the sub-microsecond part of the server's nanosecond timestamp.
  CHECK(offset + rtt2 == 1'000'000'123);
}

TEST_CASE("Outgoing values use each connection's timestamp units",
          "[ntcore][network-outgoing-queue]") {
  auto version = GENERATE(NT_4_0, NT_4_1, NT_4_2);
  auto mode =
      GENERATE(ValueSendMode::NORMAL, ValueSendMode::ALL, ValueSendMode::IMM);
  auto check = [&]<typename Message>() {
    RecordingWireConnection wire;
    wire.version = version;
    NetworkOutgoingQueue<Message> queue{wire, false};
    queue.SetTimeOffset(123);
    queue.SendValue(3, Value::MakeInteger(7, 6001), mode);
    queue.SendOutgoing(5, true);
    auto& writes =
        mode == ValueSendMode::IMM ? wire.binarySends : wire.binaryWrites;
    REQUIRE(writes.size() == 1u);
    // Decode as 4.2 to inspect the raw wire integer without scaling.
    int id;
    Value value;
    std::string error;
    std::span<const uint8_t> data{writes[0]};
    REQUIRE(WireDecodeBinary(&data, &id, &value, &error, 0, NT_4_2));
    auto expected = std::same_as<Message, ClientMessage> ? 6124 : 6001;
    CHECK(value.server_time() == (version == NT_4_2 ? expected : 6));
  };
  check.template operator()<ClientMessage>();
  check.template operator()<ServerMessage>();
}

TEST_CASE("Client receives values using negotiated timestamp units",
          "[ntcore][client]") {
  auto version = GENERATE(NT_4_0, NT_4_1, NT_4_2);
  TimeSyncTestPeer peer;
  RecordingWireConnection wire;
  wire.version = version;
  wpi::util::Logger logger;
  MockServerMessageHandler local;
  wpi::net::EventLoopRunner loop;
  loop.ExecSync([&](auto& ntLoop) {
    ClientImpl client{
        0,
        ntLoop,
        wire,
        ConnectionInfo{"", "127.0.0.1", peer.GetPort(), "127.0.0.1"},
        false,
        logger,
        [](int64_t, int64_t, bool) {},
        [](uint32_t) {}};
    client.SetLocal(&local);
    client.ProcessIncomingText(
        R"([{"method":"announce","params":{"name":"topic","id":1,"type":"int","properties":{}}}])");
    // Raw MessagePack: [1, 6, 2, 7].
    constexpr uint8_t DATA[] = {0x94, 1, 6, 2, 7};
    client.ProcessIncomingBinary(0, DATA);
  });
  REQUIRE(local.setValueCalls.size() == 1u);
  CHECK(local.setValueCalls[0].value.server_time() ==
        (version == NT_4_2 ? 6 : 6000));
}

}  // namespace wpi::nt::net
