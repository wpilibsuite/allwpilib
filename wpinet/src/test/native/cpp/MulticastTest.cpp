// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "wpi/net/MulticastResolverClient.hpp"
#include "wpi/net/MulticastServiceAnnouncer.hpp"
#include "wpi/net/MulticastServiceResolver.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/Logger.hpp"

#ifndef _WIN32
TEST_CASE("Multicast browse startup failure preserves automatic retries",
          "[multicast][service-discovery]") {
  using namespace wpi::net;

  // An empty service type must fail even when the Avahi daemon is offline.
  MulticastServiceResolver resolver{""};
  CHECK_FALSE(resolver.TryStart());
  CHECK(resolver.SetMoveCallback({}));

  auto loop = uv::Loop::Create();
  wpi::util::Logger logger;
  CHECK_FALSE(MulticastResolverClient::Create(*loop, logger, "", false));
  CHECK(loop->Run(uv::Loop::Mode::NO_WAIT));

  auto client = MulticastResolverClient::Create(*loop, logger, "");
  REQUIRE(client);
  uv::Timer::Time retryInterval{0};
  loop->Walk([&](uv::Handle& handle) {
    if (handle.GetType() == UV_TIMER && handle.IsActive()) {
      retryInterval = static_cast<uv::Timer&>(handle).GetRepeat();
    }
  });
  CHECK(retryInterval == uv::Timer::Time{1000});
  client->Close();
  CHECK(loop->Run(uv::Loop::Mode::NO_WAIT));
}
#endif

TEST_CASE("MulticastServiceAnnouncerTest EmptyText",
          "[multicast][service-discovery]") {
  const std::string_view serviceName = "TestServiceNoText";
  const std::string_view serviceType = "_wpinotxt._tcp";
  const int port = 1740;
  wpi::net::MulticastServiceAnnouncer announcer(serviceName, serviceType, port);
  wpi::net::MulticastServiceResolver resolver(serviceType);

  if (announcer.HasImplementation() && resolver.HasImplementation()) {
    announcer.Start();
    REQUIRE(resolver.TryStart());

    std::optional<int> resolvedPort;
    for (int i = 0; i < 15 && !resolvedPort; i++) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
      for (const auto& data : resolver.GetData()) {
        if (data.serviceName == serviceName) {
          resolvedPort = data.port;
          break;
        }
      }
    }

    resolver.Stop();
    announcer.Stop();

    REQUIRE(resolvedPort);
    CHECK(*resolvedPort == port);
  }
}

TEST_CASE("MulticastServiceAnnouncerTest SingleText",
          "[multicast][service-discovery]") {
  const std::string_view serviceName = "TestServiceSingle";
  const std::string_view serviceType = "_wpitxt._tcp";
  const int port = std::rand();
  std::array<std::pair<std::string, std::string>, 1> txt = {
      std::pair{"hello", "world"}};
  wpi::net::MulticastServiceAnnouncer announcer(serviceName, serviceType, port,
                                                txt);
  wpi::net::MulticastServiceResolver resolver(serviceType);

  if (announcer.HasImplementation() && resolver.HasImplementation()) {
    announcer.Start();
    REQUIRE(resolver.TryStart());

    std::this_thread::sleep_for(std::chrono::seconds(1));
  }
}
