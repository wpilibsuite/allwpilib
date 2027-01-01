// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "wpi/net/MulticastResolverClient.hpp"
#include "wpi/net/MulticastServiceAnnouncer.hpp"
#include "wpi/net/MulticastServiceResolver.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/Synchronization.hpp"

static std::string UniqueServiceName(std::string_view prefix) {
  // Concurrent or cached announcements can otherwise claim the same name.
  std::random_device random;
  return std::format("{}-{:08x}{:08x}", prefix, random(), random());
}

static auto WaitForService(wpi::net::MulticastServiceResolver& resolver,
                           std::string_view name) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
  for (;;) {
    std::chrono::duration<double> remaining =
        deadline - std::chrono::steady_clock::now();
    REQUIRE(remaining.count() > 0);
    REQUIRE(wpi::util::WaitForObject(resolver.GetEventHandle(),
                                     remaining.count(), nullptr));
    for (auto& entry : resolver.GetData()) {
      if (entry.serviceName == name) {
        return entry;
      }
    }
  }
}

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
  const auto serviceName = UniqueServiceName("TestServiceNoText");
  const std::string_view serviceType = "_wpinotxt._tcp";
  const int port = 1740;
  wpi::net::MulticastServiceAnnouncer announcer(serviceName, serviceType, port);
  wpi::net::MulticastServiceResolver resolver(serviceType);

  if (announcer.HasImplementation() && resolver.HasImplementation()) {
    announcer.Start();
    REQUIRE(resolver.TryStart());

    auto service = WaitForService(resolver, serviceName);
    CHECK(service.port == port);
    resolver.Stop();
    announcer.Stop();
  }
}

TEST_CASE("MulticastServiceAnnouncerTest SingleText",
          "[multicast][service-discovery]") {
  // Exercise startup and destruction with the original short service type.
  // Some backends require a transport suffix for discovery.
  const std::string_view serviceType = "_wpitxt";
  std::array<std::pair<std::string, std::string>, 1> txt = {
      std::pair{"hello", "world"}};
  wpi::net::MulticastServiceAnnouncer announcer("TestServiceSingle",
                                                serviceType, 12345, txt);
  wpi::net::MulticastServiceResolver resolver(serviceType);
  if (announcer.HasImplementation() && resolver.HasImplementation()) {
    announcer.Start();
    resolver.TryStart();
  }
}

TEST_CASE("MulticastServiceAnnouncerTest SingleTextRoundTrip",
          "[multicast][service-discovery]") {
  const auto serviceName = UniqueServiceName("TestServiceSingle");
  const std::string_view serviceType = "_wpitxt._tcp";
  const int port = 12345;
  std::array<std::pair<std::string, std::string>, 1> txt = {
      std::pair{"hello", "world"}};
  wpi::net::MulticastServiceAnnouncer announcer(serviceName, serviceType, port,
                                                txt);
  wpi::net::MulticastServiceResolver resolver(serviceType);

  if (announcer.HasImplementation() && resolver.HasImplementation()) {
    announcer.Start();
    REQUIRE(resolver.TryStart());

    auto service = WaitForService(resolver, serviceName);
    CHECK(std::find(service.txt.begin(), service.txt.end(), txt[0]) !=
          service.txt.end());
    resolver.Stop();
    announcer.Stop();
  }
}
