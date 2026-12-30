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

#include "wpi/net/MulticastServiceAnnouncer.hpp"
#include "wpi/net/MulticastServiceResolver.hpp"
#include "wpi/util/Synchronization.hpp"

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

TEST_CASE("MulticastServiceAnnouncerTest EmptyText",
          "[multicast][service-discovery]") {
  const std::string_view serviceName = "TestServiceNoText";
  const std::string_view serviceType = "_wpinotxt._tcp";
  const int port = 12345;
  wpi::net::MulticastServiceAnnouncer announcer(serviceName, serviceType, port);
  wpi::net::MulticastServiceResolver resolver(serviceType);

  if (announcer.HasImplementation() && resolver.HasImplementation()) {
    announcer.Start();
    resolver.Start();

    // This smoke test accepts any response for the service type.
    REQUIRE(wpi::util::WaitForObject(resolver.GetEventHandle(), 30, nullptr));
    CHECK_FALSE(resolver.GetData().empty());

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
    resolver.Start();
  }
}

TEST_CASE("MulticastServiceAnnouncerTest SingleTextRoundTrip",
          "[multicast][service-discovery]") {
  // Concurrent or cached announcements can otherwise claim the same name.
  std::random_device random;
  const auto serviceName =
      std::format("TestServiceSingle-{:08x}{:08x}", random(), random());
  const std::string_view serviceType = "_wpitxt._tcp";
  const int port = 12345;
  std::array<std::pair<std::string, std::string>, 1> txt = {
      std::pair{"hello", "world"}};
  wpi::net::MulticastServiceAnnouncer announcer(serviceName, serviceType, port,
                                                txt);
  wpi::net::MulticastServiceResolver resolver(serviceType);

  if (announcer.HasImplementation() && resolver.HasImplementation()) {
    announcer.Start();
    resolver.Start();

    auto service = WaitForService(resolver, serviceName);
    CHECK(std::find(service.txt.begin(), service.txt.end(), txt[0]) !=
          service.txt.end());
    resolver.Stop();
    announcer.Stop();
  }
}
