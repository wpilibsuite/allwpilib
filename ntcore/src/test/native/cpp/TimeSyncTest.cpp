// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "ProtocolVersions.hpp"
#include "TimeSyncTestPeer.hpp"
#include "wpi/nt/NetworkTableInstance.hpp"
#include "wpi/nt/NetworkTableListener.hpp"
#include "wpi/util/Synchronization.hpp"
#include "wpi/util/string.hpp"

class TimeSyncTest {
 public:
  TimeSyncTest()
      : m_inst(wpi::nt::NetworkTableInstance::Create()),
        m_inst2(wpi::nt::NetworkTableInstance::Create()) {}

  ~TimeSyncTest() {
    wpi::nt::NetworkTableInstance::Destroy(m_inst);
    wpi::nt::NetworkTableInstance::Destroy(m_inst2);
  }

 protected:
  wpi::nt::NetworkTableInstance m_inst;
  wpi::nt::NetworkTableInstance m_inst2;
};

TEST_CASE_METHOD(TimeSyncTest, "TimeSyncTest TestLocal",
                 "[ntcore][time-sync]") {
  auto offset = m_inst.GetServerTimeOffset();
  REQUIRE_FALSE(offset);
  CHECK(m_inst.GetTimeSyncStatus().state ==
        wpi::nt::TimeSyncEventData::State::UNSYNCHRONIZED);
}

TEST_CASE_METHOD(TimeSyncTest, "TimeSyncTest TestServer",
                 "[ntcore][time-sync]") {
  wpi::nt::NetworkTableListenerPoller poller{m_inst};
  poller.AddTimeSyncListener(false);

  m_inst.StartServer({.persistFilename = "timesynctest.json",
                      .listenAddress = "127.0.0.1",
                      .port = 10030});
  auto offset = m_inst.GetServerTimeOffset();
  REQUIRE(offset);
  REQUIRE(0 == *offset);

  auto events = poller.ReadQueue();
  REQUIRE(1u == events.size());
  auto data = events[0].GetTimeSyncEventData();
  REQUIRE(data);
  REQUIRE(data->valid);
  REQUIRE(0 == data->serverTimeOffset);
  REQUIRE(0 == data->rtt2);
  CHECK(data->state == wpi::nt::TimeSyncEventData::State::SERVER);
  NT_TimeSyncEventData status;
  NT_GetTimeSyncStatus(m_inst.GetHandle(), &status);
  CHECK(status.state == NT_TIME_SYNC_SERVER);
  CHECK(status.valid);
  CHECK(status.sampleAge == 0);
  CHECK(status.uncertainty == 0);

  m_inst.StopServer();
  offset = m_inst.GetServerTimeOffset();
  REQUIRE_FALSE(offset);

  events = poller.ReadQueue();
  REQUIRE(1u == events.size());
  data = events[0].GetTimeSyncEventData();
  REQUIRE(data);
  REQUIRE_FALSE(data->valid);
}

TEST_CASE_METHOD(TimeSyncTest, "TimeSyncTest TestClient",
                 "[ntcore][time-sync]") {
  m_inst.StartClient("client", wpi::nt::ClientOptions{});
  auto offset = m_inst.GetServerTimeOffset();
  REQUIRE_FALSE(offset);

  m_inst.StopClient();
  offset = m_inst.GetServerTimeOffset();
  REQUIRE_FALSE(offset);
}

TEST_CASE_METHOD(TimeSyncTest, "TimeSyncTest TestServerClientTimeSync",
                 "[ntcore][time-sync]") {
  wpi::nt::NetworkTableListenerPoller poller{m_inst2};
  poller.AddTimeSyncListener(false);

  m_inst.StartServer({.persistFilename = "timesynctest.json",
                      .listenAddress = "127.0.0.1",
                      .port = 10031});
  m_inst2.SetServer("127.0.0.1", 10031);
  SECTION("C++ with required UDP synchronization") {
    m_inst2.StartClient("client",
                        {.timeSyncMode = wpi::nt::TimeSyncMode::REQUIRE_UDP});
  }
  SECTION("C defaults to automatic synchronization") {
    auto identity = wpi::util::make_string("client");
    NT_StartClient(m_inst2.GetHandle(), &identity, nullptr);
  }

  // A second update distinguishes periodic synchronization from the initial
  // measurement made on a WebSocket-only connection.
  for (int i = 0; i < 2; ++i) {
    REQUIRE(wpi::util::WaitForObject(poller.GetHandle(), 5.0, nullptr));
    auto events = poller.ReadQueue();
    REQUIRE_FALSE(events.empty());
    for (const auto& event : events) {
      auto data = event.GetTimeSyncEventData();
      REQUIRE(data);
      REQUIRE(data->valid);
      CHECK(data->rtt2 >= 0);
      CHECK(data->state == wpi::nt::TimeSyncEventData::State::TRACKING);
      CHECK(data->uncertainty >= data->rtt2);
      CHECK(data->sampleAge >= 0);
    }
    REQUIRE(m_inst2.GetServerTimeOffset());
  }
}

TEST_CASE_METHOD(TimeSyncTest, "TimeSyncTest TrimListenAddress",
                 "[ntcore][time-sync]") {
  auto address = GENERATE("127.0.0.1 ", " 127.0.0.1 ");
  wpi::nt::NetworkTableListenerPoller poller{m_inst2};
  poller.AddTimeSyncListener(false);
  m_inst.StartServer(
      {.persistFilename = "", .listenAddress = address, .port = 10034});
  m_inst2.SetServer("127.0.0.1", 10034);
  m_inst2.StartClient("client");
  REQUIRE(wpi::util::WaitForObject(poller.GetHandle(), 5.0, nullptr));
  REQUIRE(m_inst2.GetServerTimeOffset());
}

TEST_CASE_METHOD(TimeSyncTest,
                 "NT 4.2 uses WebSocket time if UDP is unavailable",
                 "[ntcore][time-sync]") {
  TimeSyncTestPeer occupied;
  wpi::nt::NetworkTableListenerPoller poller{m_inst2};
  poller.AddTimeSyncListener(false);
  m_inst.StartServer({.persistFilename = "",
                      .listenAddress = "127.0.0.1",
                      .port = occupied.GetPort()});
  m_inst2.SetServer("127.0.0.1", occupied.GetPort());
  m_inst2.StartClient("client");
  REQUIRE(wpi::util::WaitForObject(poller.GetHandle(), 5.0, nullptr));
  REQUIRE(m_inst2.GetServerTimeOffset());
  auto connections = m_inst2.GetConnections();
  REQUIRE(connections.size() == 1u);
  CHECK(connections[0].protocol_version == wpi::nt::NT_4_2);
  CHECK(m_inst2.GetTimeSyncStatus().state ==
        wpi::nt::TimeSyncEventData::State::COARSE);
}

TEST_CASE_METHOD(
    TimeSyncTest,
    "NT 4.2 uses WebSocket time when either endpoint opts out of UDP",
    "[ntcore][time-sync]") {
  constexpr unsigned int PORT = 10044;
  bool disableServerUdp = GENERATE(false, true);
  wpi::nt::NetworkTableListenerPoller poller{m_inst2};
  poller.AddTimeSyncListener(false);
  m_inst2.SetServer("127.0.0.1", PORT);
  SECTION("C++ options") {
    m_inst.StartServer({.persistFilename = "",
                        .listenAddress = "127.0.0.1",
                        .port = PORT,
                        .disableUdpTimeSync = disableServerUdp});
    auto mode = disableServerUdp ? wpi::nt::TimeSyncMode::AUTO
                                 : wpi::nt::TimeSyncMode::WEBSOCKET;
    m_inst2.StartClient("client", {.timeSyncMode = mode});
  }
  SECTION("C options") {
    auto filename = wpi::util::make_string("");
    auto address = wpi::util::make_string("127.0.0.1");
    NT_ServerOptions server = NT_SERVER_OPTIONS_INIT;
    CHECK(server.port == NT_DEFAULT_PORT);
    CHECK_FALSE(server.disableUdpTimeSync);
    server.persistFilename = &filename;
    server.listenAddress = &address;
    server.port = PORT;
    server.disableUdpTimeSync = disableServerUdp;
    NT_StartServer(m_inst.GetHandle(), &server);
    auto identity = wpi::util::make_string("client");
    NT_ClientOptions client = NT_CLIENT_OPTIONS_INIT;
    CHECK(client.timeSyncMode == NT_TIME_SYNC_AUTO);
    if (!disableServerUdp) {
      client.timeSyncMode = NT_TIME_SYNC_WEBSOCKET;
    }
    NT_StartClient(m_inst2.GetHandle(), &identity, &client);
  }
  REQUIRE(wpi::util::WaitForObject(poller.GetHandle(), 5.0, nullptr));
  auto connections = m_inst2.GetConnections();
  REQUIRE(connections.size() == 1u);
  CHECK(connections[0].protocol_version == wpi::nt::NT_4_2);
  CHECK(m_inst2.GetTimeSyncStatus().state ==
        wpi::nt::TimeSyncEventData::State::COARSE);
  auto events = poller.ReadQueue();
  REQUIRE(events.size() == 1u);
  CHECK(events[0].Is(wpi::nt::EventFlags::TIME_SYNC));
  REQUIRE(events[0].GetTimeSyncEventData());
  CHECK(events[0].GetTimeSyncEventData()->state ==
        wpi::nt::TimeSyncEventData::State::COARSE);
  if (disableServerUdp) {
    TimeSyncTestPeer udp{PORT};
    CHECK(udp.GetPort() == PORT);
  }
}

TEST_CASE_METHOD(TimeSyncTest,
                 "Stopping a client retires its time sync session",
                 "[ntcore][time-sync]") {
  m_inst.StartServer(
      {.persistFilename = "", .listenAddress = "127.0.0.1", .port = 10038});
  m_inst2.SetServer("127.0.0.1", 10038);
  for (int i = 0; i < 3; ++i) {
    wpi::nt::NetworkTableListenerPoller poller{m_inst2};
    poller.AddTimeSyncListener(false);
    m_inst2.StartClient("reconnecting");
    REQUIRE(wpi::util::WaitForObject(poller.GetHandle(), 5.0, nullptr));
    REQUIRE(m_inst2.GetServerTimeOffset());
    m_inst2.StopClient();
    CHECK_FALSE(m_inst2.GetServerTimeOffset());
    auto events = poller.ReadQueue();
    REQUIRE_FALSE(events.empty());
    REQUIRE(events.back().GetTimeSyncEventData());
    CHECK_FALSE(events.back().GetTimeSyncEventData()->valid);
    CHECK(events.back().GetTimeSyncEventData()->state ==
          wpi::nt::TimeSyncEventData::State::UNSYNCHRONIZED);
  }
}
