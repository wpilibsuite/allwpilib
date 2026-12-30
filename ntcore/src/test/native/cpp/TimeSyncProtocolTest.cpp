// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "TimeSyncTestPeer.hpp"
#include "net/TimeSyncClient.hpp"
#include "net/TimeSyncServer.hpp"
#include "net/TimeSyncStructs.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/struct/DynamicStruct.hpp"
#include "wpi/util/struct/Struct.hpp"

class TimeSyncProtoTest {
 protected:
  wpi::util::Logger logger;
};

TEST_CASE_METHOD(TimeSyncProtoTest, "TimeSyncProtoTest Smoketest",
                 "[ntcore][time-sync-protocol]") {
  using namespace wpi::tsp;
  using namespace std::chrono_literals;

  TimeSyncServer server{logger, "", 5812};
  std::promise<ClockModel> first;
  auto ready = first.get_future();
  bool reported = false;
  TimeSyncClient client{logger, "127.0.0.1", 5812, [&](ClockModel model) {
                          if (!reported) {
                            reported = true;
                            first.set_value(model);
                          }
                        }};
  REQUIRE(ready.wait_for(2s) == std::future_status::ready);
  auto model = ready.get();
  CHECK(model.state == ClockModel::State::TRACKING);
  CHECK(std::chrono::abs(model.offset) < 1s);
}

TEST_CASE_METHOD(TimeSyncProtoTest, "TimeSyncProtoTest RejectMalformedPings",
                 "[ntcore][time-sync-protocol]") {
  using namespace wpi::tsp;
  using namespace std::chrono_literals;
  TimeSyncServer server{logger, "127.0.0.1", 5813};
  TimeSyncTestPeer peer;
  std::array<uint8_t, 11> bytes{};
  wpi::util::PackStruct(bytes, TspPing{TSP_VERSION, 1, 123});
  for (size_t size : {2u, 9u, 11u}) {
    REQUIRE(peer.Send(std::span{bytes}.first(size), 5813) ==
            static_cast<int>(size));
  }
  wpi::util::PackStruct(bytes, TspPing{1, 1, 123});
  REQUIRE(peer.Send(std::span{bytes}.first(10), 5813) == 10);
  wpi::util::PackStruct(bytes, TspPing{TSP_VERSION, 1, 456});
  REQUIRE(peer.Send(std::span{bytes}.first(10), 5813) == 10);
  auto packet = peer.Receive(2s);
  REQUIRE(packet);
  REQUIRE(packet->data.size() == wpi::util::Struct<TspPong>::GetSize());
  auto pong = wpi::util::UnpackStruct<TspPong>(packet->data);
  CHECK(pong.client_time == 456);
  CHECK(pong.message_id == 2);
  CHECK_FALSE(peer.Receive(100ms));
}

TEST_CASE_METHOD(TimeSyncProtoTest, "TimeSyncProtoTest AcceptsOnlyOneValidPong",
                 "[ntcore][time-sync-protocol]") {
  using namespace wpi::tsp;
  using namespace std::chrono_literals;
  TimeSyncTestPeer peer;
  std::atomic<int> updates{0};
  TimeSyncClient client{logger, "127.0.0.1", peer.GetPort(),
                        [&](auto) { ++updates; }};
  auto packet = peer.Receive(3s);
  REQUIRE(packet);
  REQUIRE(packet->data.size() == 10u);
  auto ping = wpi::util::UnpackStruct<TspPing>(packet->data);
  const auto& address = reinterpret_cast<const sockaddr&>(packet->sender);
  std::array<uint8_t, 27> data;
  auto send = [&](TspPong pong, size_t size = 26) {
    wpi::util::PackStruct(data, pong);
    REQUIRE(peer.Send(std::span{data}.first(size), address) ==
            static_cast<int>(size));
  };
  CHECK(ping.version == 2);
  TspPong valid{ping, ping.client_time, ping.client_time};
  valid.message_id = 2;
  send(valid, 18);
  send(valid, 25);
  send(valid, 27);
  auto t = ping.client_time;
  send({{1, 2, t}, t, t});
  send({{2, 1, t}, t, t});
  send({{2, 2, t + 1}, t, t});
  send({{2, 2, t}, t, UINT64_MAX});
  send(valid);
  send(valid);
  // Each new request proves the preceding reply has been processed.
  // Neither malformed nor duplicate replies can count towards acquisition.
  for (int i = 1; i < 8; ++i) {
    auto next = peer.Receive(2s);
    REQUIRE(next);
    CHECK(updates == 0);
    auto request = wpi::util::UnpackStruct<TspPing>(next->data);
    request.message_id = 2;
    send({request, request.client_time, request.client_time});
  }
  REQUIRE(peer.Receive(2s));
  CHECK(updates == 1);
}

TEST_CASE_METHOD(TimeSyncProtoTest, "TimeSyncProtoTest SchemasMatchWireSizes",
                 "[ntcore][time-sync-protocol]") {
  using namespace wpi::tsp;
  wpi::util::StructDescriptorDatabase database;
  std::string error;
  auto ping =
      database.Add("TspPing", wpi::util::Struct<TspPing>::GetSchema(), &error);
  REQUIRE(ping);
  REQUIRE(ping->IsValid());
  CHECK(ping->GetSize() == wpi::util::Struct<TspPing>::GetSize());
  auto pong =
      database.Add("TspPong", wpi::util::Struct<TspPong>::GetSchema(), &error);
  REQUIRE(pong);
  REQUIRE(pong->IsValid());
  CHECK(pong->GetSize() == wpi::util::Struct<TspPong>::GetSize());
}

TEST_CASE_METHOD(TimeSyncProtoTest,
                 "TimeSyncProtoTest NanosecondWireTimestamps",
                 "[ntcore][time-sync-protocol]") {
  using namespace wpi::tsp;
  using namespace std::chrono_literals;
  TimeSyncServer server{logger, "127.0.0.1", 5814};
  TimeSyncTestPeer peer;
  std::array<uint8_t, 10> bytes;
  constexpr uint64_t CLIENT_TIME_NS = 123'456'789;
  wpi::util::PackStruct(bytes, TspPing{TSP_VERSION, 1, CLIENT_TIME_NS});
  auto beforePong = static_cast<uint64_t>(wpi::nt::Now());
  REQUIRE(peer.Send(bytes, 5814) == 10);
  auto packet = peer.Receive(2s);
  auto afterPong = static_cast<uint64_t>(wpi::nt::Now());
  REQUIRE(packet);
  REQUIRE(packet->data.size() == 26u);
  auto pong = wpi::util::UnpackStruct<TspPong>(packet->data);
  CHECK(pong.client_time == CLIENT_TIME_NS);
  CHECK(pong.version == 2);
  CHECK(pong.server_receive_time >= beforePong);
  CHECK(pong.server_send_time >= pong.server_receive_time);
  CHECK(pong.server_send_time <= afterPong);

  auto beforePing = static_cast<uint64_t>(wpi::nt::Now());
  TimeSyncClient client{logger, "127.0.0.1", peer.GetPort(), [](auto) {}};
  packet = peer.Receive(2s);
  auto afterPing = static_cast<uint64_t>(wpi::nt::Now());
  REQUIRE(packet);
  REQUIRE(packet->data.size() == 10u);
  auto ping = wpi::util::UnpackStruct<TspPing>(packet->data);
  CHECK(ping.client_time >= beforePing);
  CHECK(ping.client_time <= afterPing);
}
