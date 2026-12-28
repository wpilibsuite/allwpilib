// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <algorithm>
#include <array>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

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

    WaitForService(resolver, serviceName);

    resolver.Stop();
    announcer.Stop();
  }
}

TEST_CASE("MulticastServiceAnnouncerTest SingleText",
          "[multicast][service-discovery]") {
  const std::string_view serviceName = "TestServiceSingle";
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
