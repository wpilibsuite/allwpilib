// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <type_traits>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/nt/ntcore_c.h"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/Synchronization.hpp"
#include "wpi/util/string.hpp"

namespace wpi::nt {

TEST_CASE("PubSubOptions version and defaults", "[ntcore][pubsub-options]") {
  static_assert(std::is_same_v<PubSubOptions, PubSubOptions1>);
  static_assert(std::is_aggregate_v<PubSubOptions>);
  constexpr NT_PubSubOptions C_OPTIONS = NT_PUBSUB_OPTIONS_INIT;
  static_assert(C_OPTIONS.structVersion == NT_PUBSUB_OPTIONS_VERSION);
  CHECK(C_OPTIONS.periodic == DEFAULT_PUB_SUB_OPTIONS.periodic);
  CHECK(C_OPTIONS.pollStorage == DEFAULT_PUB_SUB_OPTIONS.pollStorage);
  CHECK((C_OPTIONS.disableSignal != 0) ==
        DEFAULT_PUB_SUB_OPTIONS.disableSignal);
}

TEST_CASE("PubSubOptions C version handling", "[ntcore][pubsub-options]") {
  auto inst = CreateInstance();
  auto topic = GetTopic(inst, "options");
  auto type = wpi::util::make_string("double");
  auto pub = Publish(topic, NT_DOUBLE, "double", {});
  NT_PubSubOptions options = NT_PUBSUB_OPTIONS_INIT;
  options.structVersion =
      GENERATE(0, NT_PUBSUB_OPTIONS_VERSION, NT_PUBSUB_OPTIONS_VERSION + 1);
  options.disableSignal = 1;
  options.pollStorage = 2;

  auto sub = NT_Subscribe(topic, NT_DOUBLE, &type, &options);
  auto defaults = NT_Subscribe(topic, NT_DOUBLE, &type, nullptr);
  SetDouble(pub, 1.0);
  SetDouble(pub, 2.0);
  bool timedOut = false;
  bool useDefaults = options.structVersion != NT_PUBSUB_OPTIONS_VERSION;
  CHECK(wpi::util::WaitForObject(sub, 0, &timedOut) == useDefaults);
  CHECK(timedOut == !useDefaults);
  CHECK(ReadQueueDouble(sub).size() == (useDefaults ? 1u : 2u));
  CHECK(wpi::util::WaitForObject(defaults, 0, &timedOut));
  CHECK(ReadQueueDouble(defaults).size() == 1u);
  DestroyInstance(inst);
}

}  // namespace wpi::nt
