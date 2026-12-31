// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "MulticastHandleManager.hpp"
#include "wpi/net/MulticastServiceResolver.hpp"

namespace wpi::net {

class MulticastServiceResolverCTest {
 protected:
  static void AddData(MulticastServiceResolver& resolver) {
    MulticastServiceResolver::ServiceData data{};
    data.serviceName = "service";
    resolver.PushData(std::move(data));
  }

  static void AddData(WPI_MulticastServiceResolverHandle handle) {
    MulticastServiceResolver::ServiceData data;
    data.hostName = "host";
    data.serviceName = "service";
    GetMulticastManager().resolvers[handle]->PushData(std::move(data));
  }
};

TEST_CASE_METHOD(MulticastServiceResolverCTest,
                 "Resolver callbacks can drain previously queued data",
                 "[multicast][service-discovery]") {
  MulticastServiceResolver resolver{"_test._tcp"};
  AddData(resolver);
  int moves = 0;
  REQUIRE(resolver.SetMoveCallback([&](auto&& data) {
    ++moves;
    CHECK(data.serviceName == "service");
    CHECK(resolver.GetData().size() == 1);
  }));

  SECTION("Move callback consumes the result") {
    AddData(resolver);
    CHECK(moves == 1);
    CHECK(resolver.GetData().empty());
  }

  SECTION("Copy callback takes precedence and controls queueing") {
    REQUIRE(resolver.SetCopyCallback([&, count = 0](const auto&) mutable {
      CHECK(resolver.GetData().size() == 1);
      return ++count == 2;
    }));
    AddData(resolver);
    AddData(resolver);
    CHECK(moves == 0);
    CHECK(resolver.GetData().empty());
  }
}

TEST_CASE_METHOD(MulticastServiceResolverCTest,
                 "Resolver serializes results arriving during dispatch",
                 "[multicast][service-discovery]") {
  MulticastServiceResolver resolver{"_test._tcp"};
  int calls = 0;
  REQUIRE(resolver.SetCopyCallback([&](const auto& data) {
    if (++calls == 1) {
      AddData(resolver);
      CHECK(calls == 1);
      CHECK(data.serviceName == "service");
    }
    return false;
  }));
  AddData(resolver);
  CHECK(calls == 2);
  CHECK(resolver.GetData().size() == 2);
}

TEST_CASE_METHOD(MulticastServiceResolverCTest,
                 "C API resolver returns result count",
                 "[multicast][service-discovery]") {
  auto handle = WPI_CreateMulticastServiceResolver("_count._tcp");
  AddData(handle);

  int32_t count = -1;
  WPI_ServiceData* result = WPI_GetMulticastServiceResolverData(handle, &count);
  REQUIRE(result != nullptr);
  CHECK(count == 1);

  WPI_FreeServiceData(result, count);
  WPI_FreeMulticastServiceResolver(handle);
}

TEST_CASE_METHOD(MulticastServiceResolverCTest, "C API resolver result layout",
                 "[multicast][service-discovery]") {
  auto handle = WPI_CreateMulticastServiceResolver("_layout._tcp");
  AddData(handle);

  int32_t count = 0;
  WPI_ServiceData* result = WPI_GetMulticastServiceResolverData(handle, &count);
  REQUIRE(result != nullptr);
  CHECK(result[0].hostName ==
        reinterpret_cast<const char*>(result) + sizeof(WPI_ServiceData));

  WPI_FreeServiceData(result, 1);
  WPI_FreeMulticastServiceResolver(handle);
}

}  // namespace wpi::net
