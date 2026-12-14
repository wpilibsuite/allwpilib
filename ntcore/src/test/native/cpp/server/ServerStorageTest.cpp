// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "server/ServerStorage.hpp"

#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "../MockLogger.hpp"
#include "../net/MockMessageHandler.hpp"
#include "server/ServerClientLocal.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/json.hpp"

using namespace wpi::nt;
using namespace wpi::nt::server;
using wpi::util::json;

TEST_CASE("Retained values forget disconnected publishers",
          "[ntcore][server]") {
  wpi::MockLogger logger;
  ServerStorage storage{logger, [](auto, auto) {}};
  auto topic = storage.CreateTopic(nullptr, "/test", "int",
                                   json::object("retained", true));
  std::optional<ServerClientLocal> client;
  client.emplace(storage, 0, logger);
  storage.SetValue(&*client, topic, Value::MakeInteger(42, 20));
  storage.RemoveClient(&*client);

  // Reuse the address. Only the original publisher may backdate a value.
  client.emplace(storage, 0, logger);
  storage.SetValue(&*client, topic, Value::MakeInteger(1, 10));
  CHECK(topic->lastValue.GetInteger() == 42);
}

TEST_CASE("Announcements belong to a topic's lifetime", "[ntcore][server]") {
  wpi::MockLogger logger;
  ServerStorage storage{logger, [](auto, auto) {}};
  net::MockServerMessageHandler local;
  ServerClientLocal client{storage, 0, logger};
  client.SetLocal(&local, nullptr);

  // A publisher without subscriptions gets no unannounce on deletion.
  // Reuse its topic's address for a subsequent subscription announcement.
  std::optional<ServerTopic> topic;
  topic.emplace(logger, "first", "int");
  client.SendAnnounce(&*topic, 1);
  topic.emplace(logger, "second", "int");
  client.SendAnnounce(&*topic, std::nullopt);
  REQUIRE(local.announceCalls.size() == 2);
  CHECK(local.announceCalls.back().name == "second");
}

TEST_CASE("Persistent topics cannot claim meta-topic names",
          "[ntcore][server][persistence]") {
  wpi::MockLogger logger;
  ServerStorage storage{logger, [](auto, auto) {}};
  auto errors = storage.LoadPersistent(R"([
    {"name":"$pub$/a","type":"int","value":1,"properties":{"persistent":true}},
    {"name":"/a","type":"int","value":2,"properties":{"persistent":true}}
  ])");
  CHECK(errors == "0: reserved topic '$pub$/a'\n");
  auto topic = storage.GetTopic("/a");
  REQUIRE(topic);
  REQUIRE(topic->metaPub);
  CHECK(topic->metaPub->special);
  CHECK(topic->metaPub->typeStr == "msgpack");
}

TEST_CASE("ServerStorage property updates mark persistent data changed",
          "[ntcore][server][persistence]") {
  wpi::MockLogger logger;
  ServerStorage storage{logger, [](auto, auto) {}};
  auto topic = storage.CreateTopic(nullptr, "/test", "int",
                                   json::object("retained", true));
  storage.SetValue(nullptr, topic, Value::MakeInteger(42));
  storage.SetProperties(nullptr, topic, json::object("unit", "m"));
  CHECK_FALSE(storage.PersistentChanged());

  storage.SetProperties(nullptr, topic, json::object("persistent", true));
  CHECK(storage.PersistentChanged());
  CHECK_FALSE(storage.PersistentChanged());

  storage.SetProperties(nullptr, topic, json::object("unit", "cm"));
  CHECK(storage.PersistentChanged());
  storage.SetProperties(nullptr, topic, json::object("unit", nullptr));
  CHECK(storage.PersistentChanged());
  CHECK(topic->lastValue.GetInteger() == 42);

  storage.SetProperties(nullptr, topic, json::object("persistent", false));
  CHECK(storage.PersistentChanged());
  storage.SetProperties(nullptr, topic, json::object("unit", "mm"));
  CHECK_FALSE(storage.PersistentChanged());
}
