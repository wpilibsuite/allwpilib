// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "StartupOptions.hpp"

#include <cstddef>
#include <type_traits>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/nt/ntcore_c.h"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/string.hpp"

using namespace wpi::nt;

TEST_CASE("Startup option versions and defaults", "[ntcore][startup-options]") {
  static_assert(std::is_same_v<ClientOptions, ClientOptions2>);
  static_assert(std::is_same_v<ServerOptions, ServerOptions2>);
  static_assert(std::is_aggregate_v<ClientOptions>);
  static_assert(std::is_aggregate_v<ServerOptions>);
  static_assert(offsetof(NT_ClientOptions, structVersion) == 0);
  static_assert(offsetof(NT_ServerOptions, structVersion) == 0);
  constexpr NT_ClientOptions CLIENT = NT_CLIENT_OPTIONS_INIT;
  constexpr NT_ServerOptions SERVER = NT_SERVER_OPTIONS_INIT;
  static_assert(CLIENT.structVersion == NT_CLIENT_OPTIONS_VERSION);
  static_assert(SERVER.structVersion == NT_SERVER_OPTIONS_VERSION);

  const ServerOptions defaults;
  bool useNull = GENERATE(false, true);
  auto opts = detail::ReadServerOptions(useNull ? nullptr : &SERVER);
  CHECK(opts.persistFilename == defaults.persistFilename);
  CHECK(opts.listenAddress == defaults.listenAddress);
  CHECK(opts.mdnsService == defaults.mdnsService);
  CHECK(opts.port == defaults.port);
  CHECK_FALSE(opts.disableUdpTimeSync);
  auto client = detail::ReadClientOptions(useNull ? nullptr : &CLIENT);
  CHECK(client.timeSyncMode == TimeSyncMode::AUTO);
  CHECK_FALSE(client.timeSyncOnly);
}

TEST_CASE("C server startup options", "[ntcore][startup-options]") {
  auto file = wpi::util::make_string("robot.json");
  auto address = wpi::util::make_string("127.0.0.1");
  auto service = wpi::util::make_string("robot");
  NT_ServerOptions server = NT_SERVER_OPTIONS_INIT;
  server.persistFilename = &file;
  server.listenAddress = &address;
  server.mdnsService = &service;
  server.port = 0;

  server.disableUdpTimeSync = true;

  SECTION("Version 1 defaults to UDP enabled and version 2 honors the flag") {
    server.structVersion = GENERATE(1, NT_SERVER_OPTIONS_VERSION);
    auto opts = detail::ReadServerOptions(&server);
    CHECK(opts.disableUdpTimeSync == (server.structVersion >= 2));
    CHECK(opts.persistFilename == "robot.json");
    CHECK(opts.listenAddress == "127.0.0.1");
    CHECK(opts.mdnsService == "robot");
    CHECK(opts.port == 0u);
  }

  SECTION("Unsupported versions use defaults") {
    server.structVersion = GENERATE(0, NT_SERVER_OPTIONS_VERSION + 1);
    auto opts = detail::ReadServerOptions(&server);
    CHECK(opts.persistFilename == "networktables.json");
    CHECK(opts.listenAddress.empty());
    CHECK(opts.mdnsService.empty());
    CHECK(opts.port == NT_DEFAULT_PORT);
    CHECK_FALSE(opts.disableUdpTimeSync);
  }
}

TEST_CASE("C client startup options", "[ntcore][startup-options]") {
  NT_ClientOptions options = NT_CLIENT_OPTIONS_INIT;
  options.structVersion =
      GENERATE(0, 1, NT_CLIENT_OPTIONS_VERSION, NT_CLIENT_OPTIONS_VERSION + 1);
  options.timeSyncMode = NT_TIME_SYNC_WEBSOCKET;
  options.timeSyncOnly = true;
  auto opts = detail::ReadClientOptions(&options);
  if (options.structVersion == NT_CLIENT_OPTIONS_VERSION) {
    CHECK(opts.timeSyncMode == TimeSyncMode::WEBSOCKET);
    CHECK(opts.timeSyncOnly);
  } else {
    CHECK(opts.timeSyncMode == TimeSyncMode::AUTO);
    CHECK_FALSE(opts.timeSyncOnly);
  }

  auto inst = NT_CreateInstance();
  auto identity = wpi::util::make_string("test");
  NT_StartClient(inst, &identity, &options);
  CHECK(NT_GetNetworkMode(inst) == NT_NET_MODE_CLIENT);
  NT_StopClient(inst);
  NT_DestroyInstance(inst);
}
