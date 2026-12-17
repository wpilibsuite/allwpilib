// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "net/NetworkOutgoingQueue.hpp"

#include <stdint.h>

#include <chrono>
#include <deque>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../MockLogger.hpp"
#include "MockMessageHandler.hpp"
#include "ProtocolVersions.hpp"
#include "net/ClientImpl.hpp"
#include "net/ClientMessageQueue.hpp"
#include "net/Message.hpp"
#include "net/WireConnection.hpp"
#include "net/WireDecoder.hpp"
#include "wpi/nt/NetworkTableValue.hpp"
#include "wpi/util/raw_ostream.hpp"
#include "wpi/util/timestamp.hpp"

using namespace std::chrono_literals;
using std::chrono::nanoseconds;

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
  int timeSyncUpdates = 0;
  ClientImpl client{0,
                    wire,
                    false,
                    logger,
                    [&](const tsp::ClockModel& model) { ++timeSyncUpdates; },
                    [](uint32_t) {}};
  client.StartWebSocketTimeSync();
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
  int updates = 0;
  ClientImpl client{0,
                    wire,
                    false,
                    logger,
                    [&](const tsp::ClockModel& model) { ++updates; },
                    [](uint32_t) {}};
  client.StartWebSocketTimeSync();
  for (int i = 0; i < 2; ++i) {
    REQUIRE(wire.binarySends.size() == static_cast<size_t>(i + 1));
    auto [id, ping] = DecodeBinary(wire.binarySends.back());
    REQUIRE(id == -1);
    std::vector<uint8_t> response;
    wpi::util::raw_uvector_ostream os{response};
    WireEncodeBinary(os, -1, ping.GetInteger(), ping, NT_4_0);
    client.ProcessIncomingBinary(i * 3000 + 1, response);
    client.SendOutgoing((i + 1) * 3000, false);
    client.SendOutgoing((i + 1) * 3000 + 1, false);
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
  queue.SetClock({tsp::ClockModel::State::COARSE});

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
  queue.SetClock({tsp::ClockModel::State::COARSE});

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
  queue.SetClock({tsp::ClockModel::State::COARSE});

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
  NetworkOutgoingQueue<ClientMessage> queue{wire, true};
  queue.SetClock({tsp::ClockModel::State::COARSE, 0ns, 5us});

  queue.SendValue(3, Value::MakeDouble(1.0, 10'000), ValueSendMode::NORMAL);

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
  NetworkOutgoingQueue<ClientMessage> queue{wire, true};
  queue.SetClock({tsp::ClockModel::State::COARSE, 0ns, nanoseconds{offset}});
  auto value = Value::MakeInteger(7);
  value.SetTime(time);
  queue.SendValue(3, value, ValueSendMode::NORMAL);
  REQUIRE(wire.binarySends.size() == 1u);
  std::span<const uint8_t> input{wire.binarySends[0]};
  int id;
  Value received;
  std::string error;
  REQUIRE(WireDecodeBinary(&input, &id, &received, &error, 0, NT_4_2));
  CHECK(received.server_time() == expected);
}

TEST_CASE("Local queue keeps the newest value per publisher under pressure",
          "[ntcore][client]") {
  wpi::MockLogger logger;
  detail::ClientMessageQueueImpl<4 * sizeof(ClientMessage), true> queue{logger};
  queue.ClientSetValue(1, Value::MakeInteger(1, 500));
  queue.ClientUnpublish(1);
  queue.ClientPublish(1, "new", "int", wpi::util::json::object(), {});
  queue.ClientSetValue(1, Value::MakeInteger(2, 100));
  queue.ClientSetValue(2, Value::MakeInteger(3, 200));
  queue.ClientSetValue(2, Value::MakeInteger(4, 100));
  // No space for another value. Retain the old ID's value, the most
  // recent timestamp for publisher 2, and the last equal-time update.
  CHECK(queue.ClientSetValue(1, Value::MakeInteger(5, 100)));
  ClientMessage buffer[8];
  auto messages = queue.ReadQueue(buffer);
  REQUIRE(messages.size() == 5u);
  CHECK(std::get<ClientValueMsg>(messages[0].contents).value.GetInteger() == 1);
  CHECK(std::holds_alternative<UnpublishMsg>(messages[1].contents));
  CHECK(std::holds_alternative<PublishMsg>(messages[2].contents));
  CHECK(std::get<ClientValueMsg>(messages[3].contents).value.GetInteger() == 5);
  CHECK(std::get<ClientValueMsg>(messages[4].contents).value.GetInteger() == 3);
  CHECK(logger.messages.empty());

  // Draining restores the entire budget.
  for (int i = 0; i < 4; ++i) {
    queue.ClientSetValue(i, Value::MakeInteger(i, 2));
  }
  CHECK_FALSE(queue.ClientSetValue(1, Value::MakeInteger(99, 1)));
  CHECK(queue.ReadQueue(buffer).size() == 4u);
  CHECK(logger.messages.empty());
}

TEST_CASE("Loopback coalesces while waiting for a clock and drains in order",
          "[ntcore][client]") {
  RecordingWireConnection wire;
  wire.version = NT_4_1;
  wpi::util::Logger logger;
  ClientImpl client{
      0, wire, true, logger, [](const tsp::ClockModel&) {}, [](uint32_t) {}};
  ClientMessage initial[] = {
      Publish(1, "image"),
      ClientMessage{ClientValueMsg{1, Value::MakeDouble(1, 10)}}};
  client.HandleLocal(initial);
  client.SendOutgoing(5, true);
  CHECK(wire.textSends.empty());
  CHECK(wire.binarySends.empty());
  CHECK(wire.textWrites.empty());
  CHECK(wire.binaryWrites.empty());

  client.SetClock(
      {tsp::ClockModel::State::TRACKING, nanoseconds{wpi::util::Now()}, 100us});
  wire.ready = false;
  client.SendOutgoing(10, true);
  ClientMessage next[] = {
      ClientMessage{ClientValueMsg{1, Value::MakeDouble(2, 20'000)}}};
  client.HandleLocal(next);
  CHECK(wire.binarySends.empty());
  wire.ready = true;
  client.SendOutgoing(15, true);
  REQUIRE(wire.textWrites.size() == 1u);
  REQUIRE(wire.binaryWrites.size() == 1u);
  auto [id, value] = DecodeBinary(wire.binaryWrites.front());
  CHECK(id == 1);
  CHECK(value.GetDouble() == 2);
  CHECK(value.server_time() == 120'000);
}

TEST_CASE("NetworkOutgoingQueueTest LocalQueueSendsImmediately",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  NetworkOutgoingQueue<ClientMessage> queue{wire, true};
  queue.SetClock({tsp::ClockModel::State::COARSE});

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
  queue.SetClock({tsp::ClockModel::State::COARSE});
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

TEST_CASE("ClientImpl waits for the connection's clock estimate",
          "[ntcore][client]") {
  RecordingWireConnection wire;
  wire.version = NT_4_2;
  wpi::util::Logger logger;
  int updates = 0;
  ClientImpl client{0,
                    wire,
                    false,
                    logger,
                    [&](const tsp::ClockModel& model) {
                      ++updates;
                      CHECK(model.IsValid());
                      CHECK(model.offset == 1s + 123ns);
                      CHECK(model.rtt2 == 456ns);
                    },
                    [](uint32_t) {}};
  CHECK_FALSE(client.HasTimeOffset());
  CHECK(wire.binarySends.empty());
  // The TCP connection can carry RTT replies, but this client is using UDP.
  constexpr uint8_t RTT_REPLY[] = {0x94, 0xff, 1, 2, 0};
  client.ProcessIncomingBinary(0, RTT_REPLY);
  CHECK_FALSE(client.HasTimeOffset());
  client.SetClock({tsp::ClockModel::State::TRACKING, 0ns, 1s + 123ns, 456ns});
  CHECK(client.HasTimeOffset());
  CHECK(updates == 1);
  client.StartWebSocketTimeSync();
  CHECK(wire.binarySends.empty());
}

TEST_CASE("Client sends wait for a fresh clock after a forward step",
          "[ntcore][network-outgoing-queue]") {
  using State = tsp::ClockModel::State;
  bool local = GENERATE(true, false);
  auto state = GENERATE(State::TRACKING, State::HOLDOVER);
  RecordingWireConnection wire;
  wire.version = NT_4_2;
  NetworkOutgoingQueue<ClientMessage> queue{wire, local};
  // The client clock advanced, but the UDP worker hasn't run yet.
  auto step = GENERATE(2s, 30s);
  nanoseconds now{wpi::util::Now()};
  tsp::ClockModel prior{state, now - step, 1s + step};
  prior.steadyOffset = -step;
  queue.SetClock(prior);
  queue.SendValue(3, Value::MakeInteger(63, now.count()),
                  ValueSendMode::NORMAL);
  queue.SendOutgoing(5, true);
  REQUIRE(wire.binarySends.empty());
  REQUIRE(wire.binaryWrites.empty());

  queue.SetClock({State::TRACKING, now, 1s});
  queue.SendOutgoing(10, true);
  REQUIRE(wire.binaryWrites.size() == 1u);
  std::span<const uint8_t> bytes{wire.binaryWrites.front()};
  int id;
  Value value;
  std::string error;
  REQUIRE(WireDecodeBinary(&bytes, &id, &value, &error, 0, NT_4_2));
  CHECK(value.GetInteger() == 63);
  CHECK(nanoseconds{value.server_time()} == now + 1s);
}

TEST_CASE("Client preserves capture time across a local clock step",
          "[ntcore][network-outgoing-queue]") {
  using State = tsp::ClockModel::State;
  bool local = GENERATE(true, false);
  RecordingWireConnection wire;
  wire.version = NT_4_2;
  NetworkOutgoingQueue<ClientMessage> queue{wire, local};
  nanoseconds now{wpi::util::Now()};
  // The last good sample precedes the capture by 40 ms. The clock steps
  // forward 2 s before publication, then reacquires 100 ms later.
  tsp::ClockModel old{State::TRACKING, now - 2140ms, 3s, 10us, 50, 100us};
  old.steadyOffset = -2s;
  queue.SetClock(old);
  auto before = now - 2100ms;
  auto after = now - 90ms;
  queue.SendValue(1, Value::MakeInteger(51, before.count()),
                  ValueSendMode::ALL);
  old.state = State::STALE;
  queue.SetClock(old);
  queue.SendValue(1, Value::MakeInteger(52, after.count()), ValueSendMode::ALL);
  queue.SendOutgoing(5, true);
  REQUIRE(wire.binarySends.empty());
  REQUIRE(wire.binaryWrites.empty());

  queue.SetClock({State::TRACKING, now, 1s});
  queue.SendOutgoing(10, true);
  auto check = [](const auto& packet, int64_t payload, nanoseconds expected) {
    int id;
    Value value;
    std::string error;
    std::span<const uint8_t> bytes{packet};
    REQUIRE(WireDecodeBinary(&bytes, &id, &value, &error, 0, NT_4_2));
    CHECK(value.GetInteger() == payload);
    CHECK(nanoseconds{value.server_time()} == expected);
  };
  REQUIRE(wire.binaryWrites.size() == 2u);
  check(wire.binaryWrites[0], 51, before + old.OffsetAt(before));
  check(wire.binaryWrites[1], 52, after + 1s);

  // A delayed capture can first reach the queue after tracking resumes.
  queue.SetClock({State::TRACKING, now, 1s + 10us});
  queue.SendValue(2, Value::MakeInteger(53, before.count()),
                  ValueSendMode::NORMAL);
  queue.SendOutgoing(15, true);
  auto& packets = local ? wire.binarySends : wire.binaryWrites;
  REQUIRE(packets.size() == (local ? 1u : 3u));
  check(packets.back(), 53, before + old.OffsetAt(before));
}

TEST_CASE("A queued capture uses the clock at capture time",
          "[ntcore][network-outgoing-queue]") {
  RecordingWireConnection wire;
  wire.version = NT_4_2;
  NetworkOutgoingQueue<ClientMessage> queue{wire, false};
  nanoseconds now{wpi::util::Now()};
  auto capture = now - 1s;
  queue.SendValue(3, Value::MakeInteger(7, capture.count()),
                  ValueSendMode::ALL);
  tsp::ClockModel model{tsp::ClockModel::State::TRACKING, now, 123'456ns, 456ns,
                        50};
  queue.SetClock(model);
  queue.SendOutgoing(5, true);
  REQUIRE(wire.binaryWrites.size() == 1u);
  std::span<const uint8_t> bytes{wire.binaryWrites[0]};
  int id;
  Value value;
  std::string error;
  REQUIRE(WireDecodeBinary(&bytes, &id, &value, &error, 0, NT_4_2));
  CHECK(nanoseconds{value.server_time()} == capture + 123'456ns - 50us);
  CHECK(model.ToLocal(value.server_time()) == capture.count());
}

TEST_CASE("Outgoing values use each connection's timestamp units",
          "[ntcore][network-outgoing-queue]") {
  auto version = GENERATE(NT_4_0, NT_4_1, NT_4_2);
  auto mode = GENERATE(ValueSendMode::NORMAL, ValueSendMode::ALL);
  bool local = GENERATE(true, false);
  auto check = [&]<typename Message>() {
    RecordingWireConnection wire;
    wire.version = version;
    NetworkOutgoingQueue<Message> queue{wire, local};
    queue.SetClock({tsp::ClockModel::State::COARSE, 0ns, 123ns});
    queue.SendValue(3, Value::MakeInteger(7, 6001), mode);
    queue.SendOutgoing(5, true);
    auto& writes = local ? wire.binarySends : wire.binaryWrites;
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
  RecordingWireConnection wire;
  wire.version = version;
  wpi::util::Logger logger;
  MockServerMessageHandler local;
  {
    ClientImpl client{0,
                      wire,
                      false,
                      logger,
                      [](const tsp::ClockModel& model) {},
                      [](uint32_t) {}};
    client.SetLocal(&local);
    client.ProcessIncomingText(
        R"([{"method":"announce","params":{"name":"topic","id":1,"type":"int","properties":{}}}])");
    // Raw MessagePack: [1, 6, 2, 7].
    constexpr uint8_t DATA[] = {0x94, 1, 6, 2, 7};
    client.ProcessIncomingBinary(0, DATA);
  }
  REQUIRE(local.setValueCalls.size() == 1u);
  CHECK(local.setValueCalls[0].value.server_time() ==
        (version == NT_4_2 ? 6 : 6000));
}

}  // namespace wpi::nt::net
