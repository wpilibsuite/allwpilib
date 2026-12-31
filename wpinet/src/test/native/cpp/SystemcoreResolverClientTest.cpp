// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/SystemcoreResolverClient.hpp"

#include <memory>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "wpi/net/MulticastServiceResolver.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/Logger.hpp"

namespace wpi::net {

class SystemcoreResolverClientTest {
 protected:
  using Client = SystemcoreResolverClient;
  using ServiceData = Client::ServiceData;

  // Deliver records synchronously without relying on a local mDNS responder.
  static void Resolve(Client& client, ServiceData data) {
    auto resolver = client.m_resolver;
    resolver->serviceResolved(std::move(data));
  }

  std::vector<uv::Timer::Time> GetRestartIntervals() {
    std::vector<uv::Timer::Time> intervals;
    loop->Walk([&](uv::Handle& handle) {
      if (handle.GetType() == UV_TIMER && handle.IsActive()) {
        intervals.push_back(static_cast<uv::Timer&>(handle).GetRepeat());
      }
    });
    return intervals;
  }

  std::shared_ptr<uv::Loop> loop = uv::Loop::Create();
  wpi::util::Logger logger;
  ServiceData service{0xc0a80102,
                      1740,
                      "systemcore-FIRST (2)",
                      "robot.local.",
                      {{"team", " 1234 "}, {"other", "value"}}};
};

TEST_CASE_METHOD(
    SystemcoreResolverClientTest,
    "Systemcore discovery preserves service records without restarting",
    "[multicast][service-discovery]") {
  bool canStart = MulticastServiceResolver{"_Systemcore._tcp"}.TryStart();
  auto client = Client::CreateForDiscovery(*loop, logger);
  if (!canStart) {
    CHECK_FALSE(client);
    CHECK(loop->Run(uv::Loop::Mode::NO_WAIT));
    return;
  }
  REQUIRE(client);
  CHECK(GetRestartIntervals().empty());

  std::vector<ServiceData> services;
  client->serviceResolved.connect(
      [&](const ServiceData& data) { services.push_back(data); });
  client->serverResolved.connect(
      [](auto) { FAIL("Discovery should not select a server"); });

  auto other = service;
  other.serviceName = "Systemcore-OTHER";
  Resolve(*client, other);
  Resolve(*client, service);
  service.txt.clear();
  Resolve(*client, service);
  client->Close();
  CHECK(loop->Run(uv::Loop::Mode::NO_WAIT));

  REQUIRE(services.size() == 2);
  CHECK(services[0].serviceName == service.serviceName);
  CHECK(services[0].hostName == service.hostName);
  CHECK(services[0].ipv4Address == service.ipv4Address);
  CHECK(services[0].port == service.port);
  REQUIRE(services[0].txt.size() == 2);
  CHECK(services[0].txt[0].second == " 1234 ");
  CHECK(services[0].txt[1].second == "value");
  CHECK(services[1].txt.empty());
}

TEST_CASE_METHOD(SystemcoreResolverClientTest,
                 "Systemcore team filtering applies only to server results",
                 "[multicast][service-discovery]") {
  auto client = Client::Create(*loop, logger, "1234", 5810);
  REQUIRE(client);
  CHECK(GetRestartIntervals() == std::vector{uv::Timer::Time{1000}});

  int services = 0;
  std::vector<Client::ServerData> servers;
  client->serviceResolved.connect([&](const ServiceData&) { ++services; });
  client->serverResolved.connect([&](Client::ServerData data) {
    CHECK(services == 1);
    servers.push_back(std::move(data));
  });

  Resolve(*client, service);
  service.txt = {{"team", "5678"}};
  Resolve(*client, service);
  service.txt.clear();
  Resolve(*client, service);
  client->Close();
  CHECK(loop->Run(uv::Loop::Mode::NO_WAIT));

  CHECK(services == 3);
  REQUIRE(servers.size() == 1);
  CHECK(servers[0].serviceName == service.serviceName);
  CHECK(servers[0].host == "192.168.1.2");
  CHECK(servers[0].port == 5810);
}

TEST_CASE_METHOD(
    SystemcoreResolverClientTest,
    "Closing during Systemcore discovery suppresses the server result",
    "[multicast][service-discovery]") {
  auto client = Client::Create(*loop, logger, 5810);
  REQUIRE(client);
  client->serviceResolved.connect([&](const ServiceData&) { client->Close(); });
  client->serverResolved.connect(
      [](auto) { FAIL("Client was closed during discovery"); });
  Resolve(*client, service);
  CHECK(loop->Run(uv::Loop::Mode::NO_WAIT));
}

}  // namespace wpi::net
