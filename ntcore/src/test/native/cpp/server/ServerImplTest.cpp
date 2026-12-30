// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "server/ServerImpl.hpp"

#include <stddef.h>
#include <stdint.h>

#include <concepts>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../MockAssertions.hpp"
#include "../MockLogger.hpp"
#include "../TestPrinters.hpp"
#include "../net/MockClientMessageQueue.hpp"
#include "../net/MockMessageHandler.hpp"
#include "../net/MockWireConnection.hpp"
#include "Handle.hpp"
#include "net/ClientImpl.hpp"
#include "net/Message.hpp"
#include "net/WireDecoder.hpp"
#include "net/WireEncoder.hpp"
#include "wpi/nt/ntcore_c.h"
#include "wpi/nt/ntcore_cpp.hpp"

namespace wpi::nt {
namespace {

class SetPeriodicRecorder {
 public:
  std::function<void(uint32_t)> AsStdFunction() {
    return [this](uint32_t repeatMs) { calls.emplace_back(repeatMs); };
  }

  std::vector<uint32_t> calls;
};

struct WireConnectionCounts {
  size_t sendPing = 0;
  size_t ready = 0;
  size_t writeText = 0;
  size_t writeBinary = 0;
  size_t flush = 0;
  size_t lastReceivedTime = 0;
  size_t sendText = 0;
  size_t sendBinary = 0;
  size_t stopRead = 0;
  size_t startRead = 0;
  size_t disconnect = 0;
};

void CheckWireConnectionCounts(const net::MockWireConnection& wire,
                               const WireConnectionCounts& expected = {}) {
  REQUIRE(wire.sendPingCalls.size() == expected.sendPing);
  REQUIRE(static_cast<size_t>(wire.readyCalls) == expected.ready);
  REQUIRE(wire.writeTextCalls.size() == expected.writeText);
  REQUIRE(wire.writeBinaryCalls.size() == expected.writeBinary);
  REQUIRE(static_cast<size_t>(wire.flushCalls) == expected.flush);
  REQUIRE(static_cast<size_t>(wire.lastReceivedTimeCalls) ==
          expected.lastReceivedTime);
  REQUIRE(wire.sendTextCalls.size() == expected.sendText);
  REQUIRE(wire.sendBinaryCalls.size() == expected.sendBinary);
  REQUIRE(static_cast<size_t>(wire.stopReadCalls) == expected.stopRead);
  REQUIRE(static_cast<size_t>(wire.startReadCalls) == expected.startRead);
  REQUIRE(wire.disconnectCalls.size() == expected.disconnect);
}

template <typename... Expected, typename... Calls>
void CheckCallOrder(const std::vector<std::variant<Calls...>>& calls) {
  REQUIRE(calls.size() == sizeof...(Expected));
  size_t index = 0;
  (
      [&] {
        CHECK(std::holds_alternative<Expected>(calls[index]));
        ++index;
      }(),
      ...);
}

}  // namespace

class ServerImplTest {
 public:
  net::MockServerMessageHandler local;
  net::MockClientMessageQueue queue;
  wpi::MockLogger logger;
  server::ServerImpl server{logger};
};

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest AddClient",
                 "[ntcore][server]") {
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());
  CHECK(name == "test@1");
  CHECK(id != -1);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest AddDuplicateClient",
                 "[ntcore][server]") {
  net::MockWireConnection wire1;
  net::MockWireConnection wire2;
  SetPeriodicRecorder setPeriodic1;
  SetPeriodicRecorder setPeriodic2;

  auto [name1, id1] = server.AddClient("test", "connInfo", false, wire1,
                                       setPeriodic1.AsStdFunction());
  auto [name2, id2] = server.AddClient("test", "connInfo2", false, wire2,
                                       setPeriodic2.AsStdFunction());
  CHECK(name1 == "test@1");
  CHECK(id1 != -1);
  CHECK(name2 == "test@2");
  CHECK(id1 != id2);
  CHECK(id2 != -1);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest AddClient3",
                 "[ntcore][server]") {}

template <typename T>
static std::string EncodeText1(const T& msg) {
  std::string data;
  wpi::util::raw_string_ostream os{data};
  net::WireEncodeText(os, msg);
  return data;
}

template <typename T>
static std::string EncodeText(const T& msgs) {
  std::string data;
  wpi::util::raw_string_ostream os{data};
  bool first = true;
  for (auto&& msg : msgs) {
    if (first) {
      os << '[';
      first = false;
    } else {
      os << ',';
    }
    net::WireEncodeText(os, msg);
  }
  os << ']';
  return data;
}

template <typename T>
static std::vector<uint8_t> EncodeServerBinary1(const T& msg) {
  std::vector<uint8_t> data;
  wpi::util::raw_uvector_ostream os{data};
  if constexpr (std::same_as<T, net::ServerMessage>) {
    if (auto m = std::get_if<net::ServerValueMsg>(&msg.contents)) {
      net::WireEncodeBinary(os, m->topic, m->value.time(), m->value);
    }
  } else if constexpr (std::same_as<T, net::ClientMessage>) {
    if (auto m = std::get_if<net::ClientValueMsg>(&msg.contents)) {
      net::WireEncodeBinary(os, Handle{m->pubHandle}.GetIndex(),
                            m->value.time(), m->value);
    }
  }
  return data;
}

template <typename T>
static std::vector<uint8_t> EncodeServerBinary(const T& msgs) {
  std::vector<uint8_t> data;
  wpi::util::raw_uvector_ostream os{data};
  for (auto&& msg : msgs) {
    if constexpr (std::same_as<typename T::value_type, net::ServerMessage>) {
      if (auto m = std::get_if<net::ServerValueMsg>(&msg.contents)) {
        net::WireEncodeBinary(os, m->topic, m->value.time(), m->value);
      }
    } else if constexpr (std::same_as<typename T::value_type,
                                      net::ClientMessage>) {
      if (auto m = std::get_if<net::ClientValueMsg>(&msg.contents)) {
        net::WireEncodeBinary(os, m->pubuid, m->value.time(), m->value);
      }
    }
  }
  return data;
}

static std::pair<int, Value> DecodeServerBinary1(
    std::span<const uint8_t> data) {
  int id = 0;
  Value value;
  std::string error;
  bool decoded = net::WireDecodeBinary(&data, &id, &value, &error, 0);
  UNSCOPED_INFO(error);
  REQUIRE(decoded);
  REQUIRE(data.empty());
  return {id, value};
}

static void ProcessPublish(server::ServerImpl& server, int clientId, int pubuid,
                           std::string_view name) {
  std::vector<net::ClientMessage> msgs;
  msgs.emplace_back(net::ClientMessage{net::PublishMsg{
      pubuid, std::string{name}, "double", wpi::util::json::object(), {}}});
  server.ProcessIncomingText(clientId, EncodeText(msgs));
}

static void ProcessUnpublish(server::ServerImpl& server, int clientId,
                             int pubuid) {
  server.ProcessIncomingText(
      clientId,
      EncodeText(std::vector{net::ClientMessage{net::UnpublishMsg{pubuid}}}));
}

static void ProcessSubscribe(server::ServerImpl& server, int clientId,
                             int subuid, std::vector<std::string> topicNames,
                             const PubSubOptions& options) {
  std::vector<net::ClientMessage> msgs;
  msgs.emplace_back(net::ClientMessage{
      net::SubscribeMsg{subuid, std::move(topicNames), options}});
  server.ProcessIncomingText(clientId, EncodeText(msgs));
}

static void ProcessUnsubscribe(server::ServerImpl& server, int clientId,
                               int subuid) {
  std::vector<net::ClientMessage> msgs;
  msgs.emplace_back(net::ClientMessage{net::UnsubscribeMsg{subuid}});
  server.ProcessIncomingText(clientId, EncodeText(msgs));
}

static void ProcessValue(server::ServerImpl& server, int clientId, int pubuid,
                         const Value& value) {
  std::vector<net::ClientMessage> msgs;
  msgs.emplace_back(net::ClientMessage{net::ClientValueMsg{pubuid, value}});
  server.ProcessIncomingBinary(clientId, EncodeServerBinary(msgs));
}

static void DrainAndClear(server::ServerImpl& server,
                          net::MockWireConnection& wire, uint64_t curTimeMs) {
  server.SendAllOutgoing(curTimeMs, true);
  wire.writeTextCalls.clear();
  wire.writeBinaryCalls.clear();
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest PublishLocal",
                 "[ntcore][server]") {
  // publish before client connect
  server.SetLocal(&local, &queue);
  constexpr int pubuid = 1;
  constexpr int pubuid2 = 2;
  constexpr int pubuid3 = 3;

  {
    queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuid, "test", "double", wpi::util::json::object(), {}}});
    CHECK_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }

  // client connect; it should get already-published topic as soon as it
  // subscribes
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());

  {
    constexpr int subuid = 1;
    std::vector<net::ClientMessage> msgs;
    msgs.emplace_back(net::ClientMessage{
        net::SubscribeMsg{subuid, {{""}}, PubSubOptions{.prefixMatch = true}}});
    server.ProcessIncomingText(id, EncodeText(msgs));
  }

  // publish before send control
  {
    queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuid2, "test2", "double", wpi::util::json::object(), {}}});
    CHECK_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }

  server.SendAllOutgoing(100, false);

  // publish after send control
  {
    queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuid3, "test3", "double", wpi::util::json::object(), {}}});
    CHECK_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }

  server.SendAllOutgoing(200, false);

  CheckServerMessageCounts(local, {.announce = 3});
  CheckCallOrder<net::MockServerMessageHandler::AnnounceCall,
                 net::MockServerMessageHandler::AnnounceCall,
                 net::MockServerMessageHandler::AnnounceCall>(local.calls);
  CHECK(local.announceCalls[0].name == "test");
  CHECK(local.announceCalls[0].pubuid == std::optional<int>{pubuid});
  CHECK(local.announceCalls[1].name == "test2");
  CHECK(local.announceCalls[1].pubuid == std::optional<int>{pubuid2});
  CHECK(local.announceCalls[2].name == "test3");
  CHECK(local.announceCalls[2].pubuid == std::optional<int>{pubuid3});

  CHECK(setPeriodic.calls == std::vector<uint32_t>{200, 100});
  CheckWireConnectionCounts(wire, {.sendPing = 1,
                                   .ready = 2,
                                   .writeText = 3,
                                   .flush = 2,
                                   .lastReceivedTime = 1});
  CHECK(wire.sendPingCalls == std::vector<uint64_t>{100});
  CheckCallOrder<
      net::MockWireConnection::GetLastReceivedTimeCall,
      net::MockWireConnection::SendPingCall, net::MockWireConnection::ReadyCall,
      net::MockWireConnection::WriteTextCall,
      net::MockWireConnection::WriteTextCall,
      net::MockWireConnection::FlushCall, net::MockWireConnection::ReadyCall,
      net::MockWireConnection::WriteTextCall,
      net::MockWireConnection::FlushCall>(wire.calls);
  CHECK(wire.writeTextCalls[0] ==
        EncodeText1(net::ServerMessage{net::AnnounceMsg{
            "test", 3, "double", std::nullopt, wpi::util::json::object()}}));
  CHECK(wire.writeTextCalls[1] ==
        EncodeText1(net::ServerMessage{net::AnnounceMsg{
            "test2", 8, "double", std::nullopt, wpi::util::json::object()}}));
  CHECK(wire.writeTextCalls[2] ==
        EncodeText1(net::ServerMessage{net::AnnounceMsg{
            "test3", 11, "double", std::nullopt, wpi::util::json::object()}}));
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ClientSubTopicOnlyThenValue",
                 "[ntcore][server]") {
  // publish before client connect
  server.SetLocal(&local, &queue);
  constexpr int pubuid = 1;

  {
    queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuid, "test", "double", wpi::util::json::object(), {}}});
    queue.msgs.emplace_back(net::ClientMessage{
        net::ClientValueMsg{pubuid, Value::MakeDouble(1.0, 10)}});
    CHECK_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }

  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;

  // connect client
  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());

  // subscribe topics only; will not send value
  {
    constexpr int subuid = 1;
    std::vector<net::ClientMessage> msgs;
    msgs.emplace_back(net::ClientMessage{net::SubscribeMsg{
        subuid,
        {{""}},
        PubSubOptions{.topicsOnly = true, .prefixMatch = true}}});
    server.ProcessIncomingText(id, EncodeText(msgs));
  }

  server.SendOutgoing(id, 100);

  // subscribe normal; will not resend announcement, but will send value
  {
    constexpr int subuid = 2;
    std::vector<net::ClientMessage> msgs;
    msgs.emplace_back(net::ClientMessage{
        net::SubscribeMsg{subuid, {{"test"}}, PubSubOptions{}}});
    server.ProcessIncomingText(id, EncodeText(msgs));
  }

  server.SendOutgoing(id, 200);

  CheckServerMessageCounts(local, {.announce = 1});
  CheckCallOrder<net::MockServerMessageHandler::AnnounceCall>(local.calls);
  CHECK(local.announceCalls[0].name == "test");
  CHECK(local.announceCalls[0].pubuid == std::optional<int>{pubuid});
  CHECK(setPeriodic.calls == std::vector<uint32_t>{200, 100, 100});
  CheckWireConnectionCounts(wire, {.sendPing = 1,
                                   .ready = 2,
                                   .writeText = 1,
                                   .writeBinary = 1,
                                   .flush = 2,
                                   .lastReceivedTime = 1});
  CHECK(wire.sendPingCalls == std::vector<uint64_t>{100});
  CheckCallOrder<
      net::MockWireConnection::GetLastReceivedTimeCall,
      net::MockWireConnection::SendPingCall, net::MockWireConnection::ReadyCall,
      net::MockWireConnection::WriteTextCall,
      net::MockWireConnection::FlushCall, net::MockWireConnection::ReadyCall,
      net::MockWireConnection::WriteBinaryCall,
      net::MockWireConnection::FlushCall>(wire.calls);
  CHECK(wire.writeTextCalls[0] ==
        EncodeText1(net::ServerMessage{net::AnnounceMsg{
            "test", 3, "double", std::nullopt, wpi::util::json::object()}}));
  CHECK(wire.writeBinaryCalls[0] ==
        EncodeServerBinary1(net::ServerMessage{
            net::ServerValueMsg{3, Value::MakeDouble(1.0, 10)}}));
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ClientDisconnectUnpublish",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  constexpr int pubuidLocal = 1;
  constexpr int subuid = 1;

  {
    queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuidLocal, "test2", "double", wpi::util::json::object(), {}}});
    queue.msgs.emplace_back(net::ClientMessage{
        net::ClientValueMsg{pubuidLocal, Value::MakeDouble(1.0, 10)}});
    CHECK_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }

  {
    queue.msgs.emplace_back(
        net::ClientMessage{net::SubscribeMsg{subuid, {"test"}, {}}});
    CHECK_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }

  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;

  // connect client
  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());

  // publish topic
  {
    constexpr int pubuid = 1;
    std::vector<net::ClientMessage> msgs;
    msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuid, "test", "double", wpi::util::json::object(), {}}});
    server.ProcessIncomingText(id, EncodeText(msgs));
  }

  server.SendOutgoing(id, 100);

  // disconnect client
  server.RemoveClient(id);

  CheckServerMessageCounts(local, {.announce = 2, .unannounce = 1});
  CheckCallOrder<net::MockServerMessageHandler::AnnounceCall,
                 net::MockServerMessageHandler::AnnounceCall,
                 net::MockServerMessageHandler::UnannounceCall>(local.calls);
  CHECK(local.announceCalls[0].name == "test2");
  CHECK(local.announceCalls[0].pubuid == std::optional<int>{pubuidLocal});
  CHECK(local.announceCalls[1].name == "test");
  CHECK(local.announceCalls[1].pubuid == std::optional<int>{});
  CHECK(local.unannounceCalls[0].name == "test");
  CHECK(local.unannounceCalls[0].id == 0);
  CheckWireConnectionCounts(wire, {.sendPing = 1,
                                   .ready = 1,
                                   .writeText = 1,
                                   .flush = 1,
                                   .lastReceivedTime = 1});
  CHECK(wire.sendPingCalls == std::vector<uint64_t>{100});
  CheckCallOrder<net::MockWireConnection::GetLastReceivedTimeCall,
                 net::MockWireConnection::SendPingCall,
                 net::MockWireConnection::ReadyCall,
                 net::MockWireConnection::WriteTextCall,
                 net::MockWireConnection::FlushCall>(wire.calls);
  CHECK(wire.writeTextCalls[0] ==
        EncodeText1(net::ServerMessage{net::AnnounceMsg{
            "test", 8, "double", 1, wpi::util::json::object()}}));
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DisconnectDuringUnannounce",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] = server.AddClient("reader", "connInfo", true, wire,
                                     setPeriodic.AsStdFunction());

  ProcessSubscribe(server, id, 1, {"test"}, {});

  queue.msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{1, "test", "double", wpi::util::json::object(), {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  wire.writeTextCalls.clear();
  wire.onFlush = [&] {
    server.RemoveClient(id);
    return -1;
  };

  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{1}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  REQUIRE(wire.writeTextCalls.size() == 1);
  CHECK(wire.writeTextCalls[0].contains("\"unannounce\""));
  CHECK(wire.sendTextCalls.empty());

  queue.msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{2, "test", "double", wpi::util::json::object(), {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  CheckServerMessageCounts(local, {.announce = 2, .unannounce = 1});
  CHECK(local.unannounceCalls[0].name == "test");
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DisconnectDuringAnnounce",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  queue.msgs.emplace_back(
      net::ClientMessage{net::SubscribeMsg{1, {"test"}, {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  net::MockWireConnection reader;
  net::MockWireConnection publisher;
  auto [readerName, readerId] =
      server.AddClient("reader", "reader", true, reader, [](uint32_t) {});
  auto [pubName, pubId] =
      server.AddClient("pub", "pub", false, publisher, [](uint32_t) {});
  ProcessSubscribe(server, readerId, 1, {"test"}, {});

  // CreateTopic() announces the topic before attaching its first publisher.
  reader.onWriteText = [&](std::string_view) {
    server.RemoveClient(readerId);
    return -1;
  };
  ProcessPublish(server, pubId, 1, "test");
  REQUIRE(reader.writeTextCalls.size() == 1);
  ProcessValue(server, pubId, 1, Value::MakeDouble(42));
  CheckServerMessageCounts(local, {.announce = 1, .setValue = 1});
  CHECK(local.setValueCalls[0].value.GetDouble() == 42);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DisconnectDuringRemoveClient",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  queue.msgs.emplace_back(
      net::ClientMessage{net::SubscribeMsg{1, {"a", "b"}, {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  net::MockWireConnection reader;
  net::MockWireConnection publisher;
  auto [readerName, readerId] =
      server.AddClient("reader", "reader", true, reader, [](uint32_t) {});
  auto [pubName, pubId] =
      server.AddClient("pub", "pub", false, publisher, [](uint32_t) {});
  ProcessPublish(server, pubId, 1, "a");
  ProcessPublish(server, pubId, 2, "b");
  ProcessSubscribe(server, readerId, 1, {"a", "b"}, {});

  // A failed unannounce must not delete the remaining topics in the batch.
  reader.writeTextCalls.clear();
  reader.onWriteText = [&](std::string_view) {
    server.RemoveClient(readerId);
    return -1;
  };
  server.RemoveClient(pubId);
  REQUIRE(reader.writeTextCalls.size() == 1);
  CheckServerMessageCounts(local, {.announce = 2, .unannounce = 2});
  CHECK(local.unannounceCalls[0].name != local.unannounceCalls[1].name);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DisconnectDuringPublishReply",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  queue.msgs.emplace_back(
      net::ClientMessage{net::SubscribeMsg{1, {"a", "b"}, {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  net::MockWireConnection publisher;
  auto [name, id] =
      server.AddClient("pub", "pub", true, publisher, [](uint32_t) {});
  publisher.onFlush = [&] {
    server.RemoveClient(id);
    return -1;
  };

  // The first reply fails. Don't process the rest of this client's batch.
  std::vector<net::ClientMessage> msgs;
  msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{1, "a", "double", wpi::util::json::object(), {}}});
  msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{2, "b", "double", wpi::util::json::object(), {}}});
  CHECK_FALSE(server.ProcessIncomingText(id, EncodeText(msgs)));
  CHECK(publisher.sendTextCalls.empty());
  CheckServerMessageCounts(local, {.announce = 1, .unannounce = 1});
  CHECK(local.unannounceCalls[0].name == "a");
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DisconnectDuringClientsUpdate",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  queue.msgs.emplace_back(
      net::ClientMessage{net::SubscribeMsg{1, {"$clients"}, {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  net::MockWireConnection reader;
  auto [name, id] =
      server.AddClient("reader", "reader", true, reader, [](uint32_t) {});
  ProcessSubscribe(server, id, 1, {"$clients"}, {});
  net::MockWireConnection replacement;
  int replacementId = -1;
  reader.onSendBinary = [&] {
    server.RemoveClient(id);
    replacementId = server
                        .AddClient("replacement", "replacement", false,
                                   replacement, [](uint32_t) {})
                        .second;
    server.ConnectionsChanged({});
  };
  server.ConnectionsChanged({ConnectionInfo{}});

  // Both snapshots must arrive in order, regardless of subscriber order.
  REQUIRE(reader.sendBinaryCalls.size() == 1);
  CHECK(replacementId != id);
  REQUIRE(local.setValueCalls.size() == 2);
  CHECK(local.setValueCalls[0].value.GetRaw().size() > 1);
  CHECK(local.setValueCalls[1].value.GetRaw().size() == 1);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ZeroTimestampNegativeTime",
                 "[ntcore][server]") {
  // publish before client connect
  server.SetLocal(&local, &queue);
  constexpr int pubuid = 1;
  NT_Topic topicHandle = wpi::nt::Handle{0, 1, wpi::nt::Handle::TOPIC};
  constexpr int subuid = 1;
  Value defaultValue = Value::MakeDouble(1.0, 10);
  defaultValue.SetTime(0);
  defaultValue.SetServerTime(0);
  Value value = Value::MakeDouble(5, -10'000);
  local.announceReturns.emplace_back(topicHandle);

  {
    queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuid, "test", "double", wpi::util::json::object(), {}}});
    queue.msgs.emplace_back(
        net::ClientMessage{net::ClientValueMsg{pubuid, defaultValue}});
    queue.msgs.emplace_back(
        net::ClientMessage{net::SubscribeMsg{subuid, {"test"}, {}}});
    CHECK_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }

  // client connect; it should get already-published topic as soon as it
  // subscribes
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());

  // publish and send non-default value with negative time offset
  {
    constexpr int pubuid2 = 2;
    std::vector<net::ClientMessage> msgs;
    msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        pubuid2, "test", "double", wpi::util::json::object(), {}}});
    server.ProcessIncomingText(id, EncodeText(msgs));
    msgs.clear();
    msgs.emplace_back(net::ClientMessage{net::ClientValueMsg{pubuid2, value}});
    server.ProcessIncomingBinary(id, EncodeServerBinary(msgs));
  }

  CheckServerMessageCounts(local, {.announce = 1, .setValue = 2});
  CheckCallOrder<net::MockServerMessageHandler::AnnounceCall,
                 net::MockServerMessageHandler::SetValueCall,
                 net::MockServerMessageHandler::SetValueCall>(local.calls);
  CHECK(local.announceCalls[0].name == "test");
  CHECK(local.announceCalls[0].pubuid == std::optional<int>{pubuid});
  CHECK(local.setValueCalls[0].topicuid == topicHandle);
  CHECK(local.setValueCalls[0].value == defaultValue);
  CHECK(local.setValueCalls[1].topicuid == topicHandle);
  CHECK(local.setValueCalls[1].value == value);
}

// When a client re-subscribes with a shorter period for a topic it already
// matched, UpdatePeriod must be called so the outgoing queue period is updated.
//
// Bug: the original code used `added ^ removed`. When a subscription update
// matches a topic that was already subscribed (added=true AND removed=true),
// XOR evaluates to false and UpdatePeriod is never called. The topic stays in
// the old outgoing queue (longer period) even though the client asked for a
// shorter one.
//
// Fix: change to `added || removed`. Now the period is recomputed whenever
// anything changed, including the both-true re-subscribe case.
//
// Test strategy: subscribe with period=200ms, drain the queue (nextSendMs now
// 200), then re-subscribe with period=100ms. The re-subscribe causes the last
// value to be re-queued (wasSubscribed is false after erasing the old sub).
// A send at t=150 is between the two periods:
//   With fix:  SetPeriod(100) called → 100ms queue (nextSendMs=0) fires →
//              DoWriteBinary called once.
//   With bug:  SetPeriod not called → value stays in 200ms queue
//              (nextSendMs=200) → DoWriteBinary NOT called at t=150.
TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest ResubscribeShorterPeriodUpdatesTopicOutgoing",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  constexpr int pubuid = 1;
  constexpr int subuid = 1;

  // Publish topic and initial value so there is a lastValue when the client
  // subscribes.
  queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
      pubuid, "test", "double", wpi::util::json::object(), {}}});
  queue.msgs.emplace_back(net::ClientMessage{
      net::ClientValueMsg{pubuid, Value::MakeDouble(1.0, 50)}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;

  int binaryCallCount = 0;
  wire.onWriteBinary = [&](std::span<const uint8_t>) {
    ++binaryCallCount;
    return 0;
  };

  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());

  // Subscribe with period=200ms; initial value 1.0 is queued in the 200ms
  // queue via the last-value send path.
  {
    std::vector<net::ClientMessage> msgs;
    msgs.emplace_back(net::ClientMessage{net::SubscribeMsg{
        subuid, {{""}}, PubSubOptions{.periodic = 0.2, .prefixMatch = true}}});
    server.ProcessIncomingText(id, EncodeText(msgs));
  }

  // First send at t=100: drains the initial 200ms queue (nextSendMs=0 fires),
  // sends announce + initial value 1.0. After this nextSendMs[200ms]=200.
  server.SendOutgoing(id, 100);

  // Re-subscribe same subuid with period=100ms. Because the old subscriber is
  // erased first, wasSubscribed becomes false and the server re-queues the last
  // value (1.0). Where it lands depends on which queue the topic is mapped to:
  //   With fix: SetPeriod(topicId, 100) → topic maps to 100ms queue
  //             (nextSendMs=0) → value queued there.
  //   With bug: SetPeriod not called → topic still maps to 200ms queue
  //             (nextSendMs=200) → value queued there.
  {
    std::vector<net::ClientMessage> msgs;
    msgs.emplace_back(net::ClientMessage{net::SubscribeMsg{
        subuid, {{""}}, PubSubOptions{.periodic = 0.1, .prefixMatch = true}}});
    server.ProcessIncomingText(id, EncodeText(msgs));
  }

  // At t=150 (between 100ms and 200ms):
  //   With fix:  100ms queue (nextSendMs=0) fires → 1 binary write.
  //   With bug:  200ms queue (nextSendMs=200) skips → 0 binary writes.
  binaryCallCount = 0;
  server.SendOutgoing(id, 150);

  UNSCOPED_INFO(
      "Re-subscribing with a shorter period must update the topic's outgoing "
      "queue period; the re-queued last value should be sent by t=150ms (XOR "
      "bug: UpdatePeriod is skipped when added && removed are both true, "
      "leaving the topic mapped to the 200ms queue)");
  CHECK(binaryCallCount == 1);
  CheckWireConnectionCounts(wire, {.sendPing = 1,
                                   .ready = 2,
                                   .writeText = 1,
                                   .writeBinary = 2,
                                   .flush = 2,
                                   .lastReceivedTime = 1});
  CheckCallOrder<
      net::MockWireConnection::GetLastReceivedTimeCall,
      net::MockWireConnection::SendPingCall, net::MockWireConnection::ReadyCall,
      net::MockWireConnection::WriteTextCall,
      net::MockWireConnection::WriteBinaryCall,
      net::MockWireConnection::FlushCall, net::MockWireConnection::ReadyCall,
      net::MockWireConnection::WriteBinaryCall,
      net::MockWireConnection::FlushCall>(wire.calls);
}

TEST_CASE_METHOD(
    ServerImplTest,
    "ServerImplTest ReplacingSendAllSubscriptionRestoresCoalescing",
    "[ntcore][server]") {
  net::MockWireConnection pubWire;
  net::MockWireConnection subWire;
  pubWire.version = 0x0400;
  subWire.version = 0x0400;
  SetPeriodicRecorder pubSetPeriodic;
  SetPeriodicRecorder subSetPeriodic;

  auto [pubName, pubId] = server.AddClient("pub", "pub", false, pubWire,
                                           pubSetPeriodic.AsStdFunction());
  auto [subName, subId] = server.AddClient("sub", "sub", false, subWire,
                                           subSetPeriodic.AsStdFunction());

  constexpr int pubuid = 1;
  constexpr int subuid = 1;
  ProcessPublish(server, pubId, pubuid, "topic");
  ProcessSubscribe(server, subId, subuid, {"topic"},
                   PubSubOptions{.sendAll = true});
  DrainAndClear(server, subWire, 5);

  ProcessSubscribe(server, subId, subuid, {"topic"}, PubSubOptions{});
  DrainAndClear(server, subWire, 10);

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(1.0, 10'000));
  ProcessValue(server, pubId, pubuid, Value::MakeDouble(2.0, 20'000));
  server.SendAllOutgoing(15, true);

  REQUIRE(subWire.writeBinaryCalls.size() == 1u);
  auto [topicId, value] = DecodeServerBinary1(subWire.writeBinaryCalls[0]);
  CHECK(topicId >= 0);
  CHECK(value.time() == 20'000);
  CHECK(value.GetDouble() == 2.0);
}

TEST_CASE_METHOD(
    ServerImplTest,
    "ServerImplTest RemovingSendAllSubscriptionLeavesNormalCoalescing",
    "[ntcore][server]") {
  net::MockWireConnection pubWire;
  net::MockWireConnection subWire;
  pubWire.version = 0x0400;
  subWire.version = 0x0400;
  SetPeriodicRecorder pubSetPeriodic;
  SetPeriodicRecorder subSetPeriodic;

  auto [pubName, pubId] = server.AddClient("pub", "pub", false, pubWire,
                                           pubSetPeriodic.AsStdFunction());
  auto [subName, subId] = server.AddClient("sub", "sub", false, subWire,
                                           subSetPeriodic.AsStdFunction());

  constexpr int pubuid = 1;
  constexpr int normalSubuid = 1;
  constexpr int allSubuid = 2;
  ProcessPublish(server, pubId, pubuid, "topic");
  ProcessSubscribe(server, subId, normalSubuid, {"topic"}, PubSubOptions{});
  ProcessSubscribe(server, subId, allSubuid, {"topic"},
                   PubSubOptions{.sendAll = true});
  DrainAndClear(server, subWire, 5);

  ProcessUnsubscribe(server, subId, allSubuid);
  DrainAndClear(server, subWire, 10);

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(1.0, 10'000));
  ProcessValue(server, pubId, pubuid, Value::MakeDouble(2.0, 20'000));
  server.SendAllOutgoing(15, true);

  REQUIRE(subWire.writeBinaryCalls.size() == 1u);
  auto [topicId, value] = DecodeServerBinary1(subWire.writeBinaryCalls[0]);
  CHECK(topicId >= 0);
  CHECK(value.time() == 20'000);
  CHECK(value.GetDouble() == 2.0);
}

TEST_CASE_METHOD(
    ServerImplTest,
    "ServerImplTest RemovingFinalValueSubscriptionStopsFutureDelivery",
    "[ntcore][server]") {
  net::MockWireConnection pubWire;
  net::MockWireConnection subWire;
  pubWire.version = 0x0400;
  subWire.version = 0x0400;
  SetPeriodicRecorder pubSetPeriodic;
  SetPeriodicRecorder subSetPeriodic;

  auto [pubName, pubId] = server.AddClient("pub", "pub", false, pubWire,
                                           pubSetPeriodic.AsStdFunction());
  auto [subName, subId] = server.AddClient("sub", "sub", false, subWire,
                                           subSetPeriodic.AsStdFunction());

  constexpr int pubuid = 1;
  constexpr int subuid = 1;
  ProcessPublish(server, pubId, pubuid, "topic");
  ProcessSubscribe(server, subId, subuid, {"topic"}, PubSubOptions{});
  DrainAndClear(server, subWire, 5);

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(1.0, 10'000));
  ProcessUnsubscribe(server, subId, subuid);
  server.SendAllOutgoing(10, true);

  REQUIRE(subWire.writeBinaryCalls.size() == 1u);
  auto [topicId, value] = DecodeServerBinary1(subWire.writeBinaryCalls[0]);
  CHECK(topicId >= 0);
  CHECK(value.time() == 10'000);
  CHECK(value.GetDouble() == 1.0);
  subWire.writeBinaryCalls.clear();

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(2.0, 20'000));
  server.SendAllOutgoing(15, true);
  CHECK(subWire.writeBinaryCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest "
                 "ReplacingValueSubscriptionWithTopicsOnlyStopsFutureDelivery",
                 "[ntcore][server]") {
  net::MockWireConnection pubWire;
  net::MockWireConnection subWire;
  pubWire.version = 0x0400;
  subWire.version = 0x0400;
  SetPeriodicRecorder pubSetPeriodic;
  SetPeriodicRecorder subSetPeriodic;

  auto [pubName, pubId] = server.AddClient("pub", "pub", false, pubWire,
                                           pubSetPeriodic.AsStdFunction());
  auto [subName, subId] = server.AddClient("sub", "sub", false, subWire,
                                           subSetPeriodic.AsStdFunction());

  constexpr int pubuid = 1;
  constexpr int subuid = 1;
  ProcessPublish(server, pubId, pubuid, "topic");
  ProcessSubscribe(server, subId, subuid, {"topic"}, PubSubOptions{});
  DrainAndClear(server, subWire, 5);

  ProcessSubscribe(server, subId, subuid, {"topic"},
                   PubSubOptions{.topicsOnly = true});
  DrainAndClear(server, subWire, 10);

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(1.0, 10'000));
  ProcessValue(server, pubId, pubuid, Value::MakeDouble(2.0, 20'000));
  server.SendAllOutgoing(15, true);

  CHECK(subWire.writeBinaryCalls.empty());
}

TEST_CASE_METHOD(
    ServerImplTest,
    "ServerImplTest ReplacingSubscriptionTopicSelectionStopsOldTopicDelivery",
    "[ntcore][server]") {
  net::MockWireConnection pubWire;
  net::MockWireConnection subWire;
  pubWire.version = 0x0400;
  subWire.version = 0x0400;
  SetPeriodicRecorder pubSetPeriodic;
  SetPeriodicRecorder subSetPeriodic;

  auto [pubName, pubId] = server.AddClient("pub", "pub", false, pubWire,
                                           pubSetPeriodic.AsStdFunction());
  auto [subName, subId] = server.AddClient("sub", "sub", false, subWire,
                                           subSetPeriodic.AsStdFunction());

  constexpr int pubuid = 1;
  constexpr int subuid = 1;
  ProcessPublish(server, pubId, pubuid, "old");
  ProcessSubscribe(server, subId, subuid, {"old"}, PubSubOptions{});
  DrainAndClear(server, subWire, 5);

  ProcessSubscribe(server, subId, subuid, {"new"}, PubSubOptions{});
  DrainAndClear(server, subWire, 10);

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(1.0, 10'000));
  ProcessValue(server, pubId, pubuid, Value::MakeDouble(2.0, 20'000));
  server.SendAllOutgoing(15, true);

  CHECK(subWire.writeBinaryCalls.empty());
}

TEST_CASE_METHOD(
    ServerImplTest,
    "ServerImplTest RemainingOverlappingSendAllSubscriptionKeepsAll",
    "[ntcore][server]") {
  net::MockWireConnection pubWire;
  net::MockWireConnection subWire;
  pubWire.version = 0x0400;
  subWire.version = 0x0400;
  SetPeriodicRecorder pubSetPeriodic;
  SetPeriodicRecorder subSetPeriodic;

  auto [pubName, pubId] = server.AddClient("pub", "pub", false, pubWire,
                                           pubSetPeriodic.AsStdFunction());
  auto [subName, subId] = server.AddClient("sub", "sub", false, subWire,
                                           subSetPeriodic.AsStdFunction());

  constexpr int pubuid = 1;
  constexpr int exactSubuid = 1;
  constexpr int prefixSubuid = 2;
  ProcessPublish(server, pubId, pubuid, "topic");
  ProcessSubscribe(server, subId, exactSubuid, {"topic"},
                   PubSubOptions{.sendAll = true});
  ProcessSubscribe(server, subId, prefixSubuid, {"top"},
                   PubSubOptions{.sendAll = true, .prefixMatch = true});
  DrainAndClear(server, subWire, 5);

  ProcessUnsubscribe(server, subId, exactSubuid);
  DrainAndClear(server, subWire, 10);

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(1.0, 10'000));
  ProcessValue(server, pubId, pubuid, Value::MakeDouble(2.0, 20'000));
  server.SendAllOutgoing(15, true);

  REQUIRE(subWire.writeBinaryCalls.size() == 2u);
  auto [topicId0, value0] = DecodeServerBinary1(subWire.writeBinaryCalls[0]);
  auto [topicId1, value1] = DecodeServerBinary1(subWire.writeBinaryCalls[1]);
  CHECK(topicId0 == topicId1);
  CHECK(value0.time() == 10'000);
  CHECK(value0.GetDouble() == 1.0);
  CHECK(value1.time() == 20'000);
  CHECK(value1.GetDouble() == 2.0);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest LocalUnsubscribeStopsFutureDelivery",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);

  net::MockWireConnection pubWire;
  pubWire.version = 0x0400;
  SetPeriodicRecorder pubSetPeriodic;

  auto [pubName, pubId] = server.AddClient("pub", "pub", false, pubWire,
                                           pubSetPeriodic.AsStdFunction());

  constexpr int pubuid = 1;
  constexpr int subuid = 1;
  ProcessPublish(server, pubId, pubuid, "topic");
  queue.msgs.emplace_back(
      net::ClientMessage{net::SubscribeMsg{subuid, {"topic"}, {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  local.calls.clear();
  local.setValueCalls.clear();

  queue.msgs.emplace_back(net::ClientMessage{net::UnsubscribeMsg{subuid}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  ProcessValue(server, pubId, pubuid, Value::MakeDouble(1.0, 10'000));

  CHECK(local.setValueCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest InvalidPubUid",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);

  // connect client
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());

  server.ProcessIncomingText(
      id,
      "[{\"method\":\"publish\",\"params\":{\"type\":\"string\",\"name\":"
      "\"myvalue\",\"pubuid\":2147483647,\"properties\":{}}}]");
  logger.CheckMessage(NT_LOG_WARNING, "0: pubuid out of range");
  CheckNoServerCalls(local);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest RejectsNetworkPublishOfReservedTopic",
                 "[ntcore][server]") {
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] = server.AddClient("test", "connInfo", false, wire,
                                     setPeriodic.AsStdFunction());
  std::vector<net::ClientMessage> msgs;
  msgs.emplace_back(net::ClientMessage{net::PublishMsg{
      1, "$clients", "msgpack", wpi::util::json::object(), {}}});

  server.ProcessIncomingText(id, EncodeText(msgs));
  server.SendOutgoing(id, 100);

  logger.CheckMessage(NT_LOG_WARNING,
                      "client 1 publish of reserved topic '$clients' ignored");
  CHECK(wire.writeTextCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest AcksOnlyPropertyRequester",
                 "[ntcore][server]") {
  net::MockWireConnection publisher;
  net::MockWireConnection subscriber;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  ProcessPublish(server, pubId, 1, "topic");
  ProcessSubscribe(server, subId, 1, {"topic"}, {});

  auto update = wpi::util::json::object("unit", "m");
  server.ProcessIncomingText(
      subId, EncodeText(std::vector{
                 net::ClientMessage{net::SetPropertiesMsg{"topic", update}}}));
  server.SendAllOutgoing(100, false);

  REQUIRE(subscriber.writeTextCalls.size() == 2);
  CHECK(subscriber.writeTextCalls.back() ==
        EncodeText1(net::ServerMessage{
            net::PropertiesUpdateMsg{"topic", update, true}}));
  REQUIRE(publisher.writeTextCalls.size() == 2);
  CHECK(publisher.writeTextCalls.back() ==
        EncodeText1(net::ServerMessage{
            net::PropertiesUpdateMsg{"topic", update, false}}));
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest DuplicatePubUidKeepsOriginalTopic",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  queue.msgs.emplace_back(
      net::ClientMessage{net::SubscribeMsg{1, {"original", "other"}, {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));

  net::MockWireConnection wire;
  auto [name, id] = server.AddClient("pub", "", false, wire, [](uint32_t) {});
  ProcessPublish(server, id, 1, "original");
  ProcessPublish(server, id, 1, "other");
  ProcessValue(server, id, 1, Value::MakeDouble(42));
  server.SendOutgoing(id, 100);

  logger.CheckMessage(NT_LOG_WARNING, "client 1 duplicate publish of pubuid 1");
  REQUIRE(wire.writeTextCalls.size() == 1);
  CHECK(wire.writeTextCalls[0].contains("\"original\""));
  CheckServerMessageCounts(local, {.announce = 1, .setValue = 1});
  CHECK(local.announceCalls[0].name == "original");
  CHECK(local.setValueCalls[0].value.GetDouble() == 42);

  // A repeat for the same topic still gets its publish reply.
  ProcessPublish(server, id, 1, "original");
  server.SendOutgoing(id, 200);
  REQUIRE(wire.writeTextCalls.size() == 2);
  CHECK(wire.writeTextCalls[1] == wire.writeTextCalls[0]);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ReservesLocalMetaTopicNames",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  queue.msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{1, "$pub$/a", "msgpack", wpi::util::json::object(), {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  logger.CheckMessage(NT_LOG_WARNING,
                      "client 0 publish of reserved topic '$pub$/a' ignored");
  REQUIRE(local.announceCalls.empty());

  // Only the server owns the meta-topic, even when it already exists.
  queue.msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{2, "/a", "double", wpi::util::json::object(), {}}});
  queue.msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{3, "$sub$/a", "msgpack", wpi::util::json::object(), {}}});
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{1}});
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{3}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  REQUIRE(local.announceCalls.size() == 1);
  CHECK(local.announceCalls[0].name == "/a");
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest PublisherTimerWithoutSubscriptions",
                 "[ntcore][server]") {
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] =
      server.AddClient("pub", "", false, wire, setPeriodic.AsStdFunction());
  ProcessPublish(server, id, 1, "topic");

  REQUIRE(setPeriodic.calls == std::vector<uint32_t>{200});
  server.SendOutgoing(id, setPeriodic.calls.back());
  REQUIRE(wire.writeTextCalls.size() == 1);
  CHECK(wire.writeTextCalls[0].contains("\"pubuid\":1"));
  CHECK(wire.sendPingCalls == std::vector<uint64_t>{200});

  // Slow subscriptions and removing the last one must still allow pings.
  ProcessSubscribe(server, id, 1, {"topic"}, {.periodic = 2.0});
  CHECK(setPeriodic.calls.back() == 200);
  ProcessSubscribe(server, id, 2, {"topic"}, {.periodic = 0.02});
  CHECK(setPeriodic.calls.back() == 20);
  ProcessUnsubscribe(server, id, 2);
  CHECK(setPeriodic.calls.back() == 200);
  ProcessUnsubscribe(server, id, 1);
  CHECK(setPeriodic.calls.back() == 200);
  server.SendOutgoing(id, 400);
  CHECK(wire.sendPingCalls == std::vector<uint64_t>{200, 400});
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest LoopbackClientPingTimer",
                 "[ntcore][server]") {
  net::MockWireConnection wire;
  SetPeriodicRecorder setPeriodic;
  auto [name, id] =
      server.AddClient("loopback", "", true, wire, setPeriodic.AsStdFunction());
  REQUIRE(setPeriodic.calls == std::vector<uint32_t>{200});
  server.SendOutgoing(id, setPeriodic.calls.back());
  CHECK(wire.sendPingCalls == std::vector<uint64_t>{200});
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest UnsubscribedQueuesDrainWithoutFlush",
                 "[ntcore][server]") {
  net::MockWireConnection publisher;
  net::MockWireConnection subscriber;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;

  // The first batch sets the next deadline for the queue shared by topics
  // with no remaining subscriptions. The second batch must still drain.
  for (int i = 1; i <= 2; ++i) {
    auto name = std::to_string(i);
    ProcessSubscribe(server, subId, i, {name}, {.periodic = 10.0});
    ProcessPublish(server, pubId, i, name);
    ProcessValue(server, pubId, i, Value::MakeDouble(i));
    ProcessUnsubscribe(server, subId, i);
    server.SendOutgoing(subId, i * 200);

    REQUIRE(subscriber.writeTextCalls.size() == static_cast<size_t>(i));
    REQUIRE(subscriber.writeBinaryCalls.size() == static_cast<size_t>(i));
    auto [id, value] = DecodeServerBinary1(subscriber.writeBinaryCalls.back());
    CHECK(value.GetDouble() == i);
  }
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest UnannouncesToAllAnnouncedClients",
                 "[ntcore][server]") {
  net::MockWireConnection publisher;
  net::MockWireConnection subscriber;
  net::MockWireConnection unrelated;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  server.AddClient("other", "", false, unrelated, [](uint32_t) {});

  ProcessPublish(server, pubId, 1, "topic");
  ProcessSubscribe(server, subId, 1, {"topic"}, {});
  ProcessUnsubscribe(server, subId, 1);
  ProcessUnpublish(server, pubId, 1);
  server.SendAllOutgoing(200, false);

  REQUIRE(publisher.writeTextCalls.size() == 2);
  REQUIRE(subscriber.writeTextCalls.size() == 2);
  CHECK(publisher.writeTextCalls[1].contains("\"unannounce\""));
  CHECK(subscriber.writeTextCalls[1] == publisher.writeTextCalls[1]);
  CHECK(unrelated.writeTextCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest ReusedTopicIdPreservesWireOrder",
                 "[ntcore][server]") {
  net::MockWireConnection publisher;
  net::MockWireConnection subscriber;
  subscriber.version = 0x0400;  // Keep ping traffic out of the call order.
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  ProcessSubscribe(server, subId, 1, {"old"}, {.periodic = 1.0});
  ProcessSubscribe(server, subId, 2, {"new"}, {.periodic = 0.02});
  ProcessPublish(server, pubId, 1, "old");
  server.SendOutgoing(subId, 100);
  REQUIRE(subscriber.writeTextCalls.size() == 1);
  subscriber.calls.clear();

  ProcessValue(server, pubId, 1, Value::MakeDouble(1.0, 10'000));
  bool unsubscribe = GENERATE(false, true);
  CAPTURE(unsubscribe);
  if (unsubscribe) {
    ProcessUnsubscribe(server, subId, 1);
  }
  ProcessUnpublish(server, pubId, 1);

  // Each deletion frees a topic and two meta-topics. Fill the 16-slot
  // freelist so the next publish reuses the old topic's ID.
  for (int i = 0; i < 5; ++i) {
    ProcessPublish(server, pubId, 1, "filler");
    ProcessUnpublish(server, pubId, 1);
  }
  ProcessPublish(server, pubId, 1, "new");
  ProcessValue(server, pubId, 1, Value::MakeDouble(2.0, 20'000));
  server.SendOutgoing(subId, 200);

  using Wire = net::MockWireConnection;
  CheckCallOrder<Wire::ReadyCall, Wire::WriteBinaryCall, Wire::WriteTextCall,
                 Wire::WriteTextCall, Wire::WriteBinaryCall, Wire::FlushCall>(
      subscriber.calls);
  REQUIRE(subscriber.writeBinaryCalls.size() == 2);
  auto [id, oldValue] = DecodeServerBinary1(subscriber.writeBinaryCalls[0]);
  auto [newId, newValue] = DecodeServerBinary1(subscriber.writeBinaryCalls[1]);
  CHECK(newId == id);
  CHECK(oldValue.GetDouble() == 1.0);
  CHECK(newValue.GetDouble() == 2.0);
  REQUIRE(subscriber.writeTextCalls.size() == 3);
  CHECK(subscriber.writeTextCalls[1] ==
        EncodeText1(net::ServerMessage{net::UnannounceMsg{"old", id}}));
  CHECK(subscriber.writeTextCalls[2] ==
        EncodeText1(net::ServerMessage{net::AnnounceMsg{
            "new", id, "double", std::nullopt, wpi::util::json::object()}}));

  ProcessValue(server, pubId, 1, Value::MakeDouble(3.0, 30'000));
  server.SendOutgoing(subId, 220);
  REQUIRE(subscriber.writeBinaryCalls.size() == 3);
  auto [laterId, laterValue] =
      DecodeServerBinary1(subscriber.writeBinaryCalls[2]);
  CHECK(laterId == id);
  CHECK(laterValue.GetDouble() == 3.0);
}

static void SetLocalRawValue(ServerImplTest& test, int id, size_t size,
                             uint8_t value) {
  test.queue.msgs.emplace_back(net::ClientMessage{net::ClientValueMsg{
      id, Value::MakeRaw(std::vector<uint8_t>(size, value), 10'000 * value)}});
  REQUIRE_FALSE(test.server.ProcessLocalMessages(UINT_MAX));
}

static void PublishLocalRaw(ServerImplTest& test, int id, size_t size) {
  test.queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
      id, "data/" + std::to_string(id), "raw", wpi::util::json::object(), {}}});
  SetLocalRawValue(test, id, size, static_cast<uint8_t>(id));
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest BoundsPendingPropertyReplies",
                 "[ntcore][server]") {
  net::MockWireConnection wire;
  wire.defaultReady = false;
  auto id = server.AddClient("pub", "", false, wire, [](uint32_t) {}).second;
  ProcessPublish(server, id, 1, "topic");
  std::string payload(128 * 1024, 'x');
  for (int i = 0; i < 32 && wire.disconnectCalls.empty(); ++i) {
    payload.front() = i % 2 ? 'x' : 'y';
    auto update = wpi::util::json::object("unit", payload);
    // The peer is still sending updates while its replies are blocked.
    wire.defaultLastReceivedTime = (i + 1) * 100;
    server.ProcessIncomingText(
        id, EncodeText(std::vector{
                net::ClientMessage{net::SetPropertiesMsg{"topic", update}}}));
    server.SendOutgoing(id, wire.defaultLastReceivedTime);
    CHECK(wire.GetOutgoingSize() <= net::WireConnection::MAX_OUTGOING_BYTES);
  }
  REQUIRE(wire.disconnectCalls.size() == 1);
  CHECK(wire.disconnectCalls.front() == "outgoing queue full");
  CHECK(wire.writeTextCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest CompactArrayFrame",
                 "[ntcore][server]") {
  net::MockWireConnection publisher, subscriber;
  publisher.version = subscriber.version = 0x0400;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  // Each decoded array fits individually, but the three together exceed
  // the outgoing budget even though they arrived in one small frame.
  constexpr int COUNT = 200'000;
  static_assert(3 * COUNT * sizeof(int64_t) >
                net::WireConnection::MAX_OUTGOING_BYTES);
  std::vector<net::ClientMessage> pubs, changes;
  for (int i = 1; i <= 3; ++i) {
    pubs.emplace_back(
        net::ClientMessage{net::PublishMsg{i,
                                           "data/" + std::to_string(i),
                                           "int[]",
                                           wpi::util::json::object(),
                                           {}}});
    changes.emplace_back(net::ClientMessage{net::ClientValueMsg{
        i, Value::MakeIntegerArray(std::vector<int64_t>(COUNT, i), 10'000)}});
  }
  server.ProcessIncomingText(pubId, EncodeText(pubs));
  ProcessSubscribe(server, subId, 1, {"data/"}, {.prefixMatch = true});
  server.SendOutgoing(subId, 100);
  REQUIRE(subscriber.writeTextCalls.size() == 3);
  auto frame = EncodeServerBinary(changes);
  REQUIRE(frame.size() < 2 * 1024 * 1024);
  server.ProcessIncomingBinary(pubId, frame);
  server.SendOutgoing(subId, 200);
  CHECK(subscriber.disconnectCalls.empty());
  REQUIRE(subscriber.writeBinaryCalls.size() == 3);
  for (int i = 0; i < 3; ++i) {
    auto [topic, value] = DecodeServerBinary1(subscriber.writeBinaryCalls[i]);
    CHECK(value.time() == 10'000);
    REQUIRE(value.GetIntegerArray().size() == COUNT);
    CHECK(value.GetIntegerArray().front() == i + 1);
  }
  CHECK(subscriber.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest RetryHeartbeatAfterDrain",
                 "[ntcore][server]") {
  struct Wire final : net::MockWireConnection {
    bool CanSendPing() const final { return GetOutgoingSize() == 0; }
  } wire;
  server.SetLocal(&local, &queue);
  PublishLocalRaw(*this, 1, 16);
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/1"}, {.periodic = 2.0});
  wire.defaultReady = false;
  server.SendOutgoing(id, 100);
  CHECK(wire.sendPingCalls.empty());
  wire.defaultReady = true;
  server.SendOutgoing(id, 120);
  REQUIRE(wire.writeBinaryCalls.size() == 1);
  CHECK(wire.sendPingCalls == std::vector<uint64_t>{120});
  // Even a continuous stream must give a due ping a turn.
  for (int t = 320; t <= 920; t += 200) {
    SetLocalRawValue(*this, 1, 16, t / 100);
    server.SendOutgoing(id, t);
    CHECK(wire.GetOutgoingSize() == 0);
  }
  CHECK(wire.sendPingCalls.size() == 5);
  CHECK(wire.writeBinaryCalls.size() == 5);
  CHECK(wire.disconnectCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest TimeoutWhenFirstPingCannotFit",
                 "[ntcore][server]") {
  struct Wire final : net::MockWireConnection {
    bool CanSendPing() const final {
      return GetOutgoingSize() < MAX_OUTGOING_BYTES;
    }
  } wire;
  wire.version = 0x0401;
  wire.defaultReady = false;
  wire.defaultLastReceivedTime = GENERATE(0u, 1000u);
  CAPTURE(wire.defaultLastReceivedTime);
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  // An outstanding write prevents even the first ping from fitting.
  REQUIRE(wire.ReserveOutgoing(net::WireConnection::MAX_OUTGOING_BYTES));
  for (int t = 1000; t <= 2000; t += 200) {
    server.SendOutgoing(id, t);
    REQUIRE(wire.disconnectCalls.empty());
  }
  SECTION("No response") {
    server.SendOutgoing(id, 2200);
  }
  SECTION("Incoming traffic restarts the timeout") {
    wire.defaultLastReceivedTime = 2100;
    server.SendOutgoing(id, 2200);
    server.SendOutgoing(id, 3000);
    REQUIRE(wire.disconnectCalls.empty());
    server.SendOutgoing(id, 3200);
  }
  CHECK(wire.sendPingCalls.empty());
  REQUIRE(wire.disconnectCalls.size() == 1);
  CHECK(wire.disconnectCalls.front() == "connection timed out");
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest PropertyAfterStartupPublish",
                 "[ntcore][server]") {
  net::MockWireConnection wire;
  net::ClientImpl client{
      0, wire, false, logger, [](int64_t, int64_t, bool) {}, [](uint32_t) {}};
  std::vector<net::ClientMessage> messages;
  messages.emplace_back(net::ClientMessage{
      net::PublishMsg{0, "data/fast", "raw", wpi::util::json::object(),
                      PubSubOptions{.periodic = 0.1}}});
  messages.emplace_back(net::ClientMessage{net::PublishMsg{
      1, "data/first", "raw",
      wpi::util::json::object("description", std::string(1'500'000, 'x')),
      PubSubOptions{.periodic = 10.0}}});
  messages.emplace_back(net::ClientMessage{
      net::PublishMsg{2, "data/second", "raw", wpi::util::json::object(),
                      PubSubOptions{.periodic = 10.0}}});
  // The second slow publisher is staged only after the first batch drains.
  client.HandleLocal(messages);
  client.ProcessIncomingBinary(1, wire.sendBinaryCalls.at(0));
  client.SendOutgoing(100, false);
  REQUIRE(client.CanReadLocal());
  enum class Timing { DURING_REPLAY, AFTER_REPLAY, BUSY };
  auto timing =
      GENERATE(Timing::DURING_REPLAY, Timing::AFTER_REPLAY, Timing::BUSY);
  CAPTURE(timing);
  if (timing != Timing::DURING_REPLAY) {
    client.SendInitial();
    wire.defaultReady = timing != Timing::BUSY;
    client.SendOutgoing(200, false);
    if (!wire.defaultReady) {
      CHECK_FALSE(client.CanReadLocal());
      wire.defaultReady = true;
      client.SendOutgoing(300, false);
    }
  }
  messages.clear();
  messages.emplace_back(net::ClientMessage{net::SetPropertiesMsg{
      "data/second", wpi::util::json::object("retained", true)}});
  REQUIRE(client.CanReadLocal());
  client.HandleLocal(messages);
  client.SendInitial();
  for (int t = 400; t <= 600; t += 100) {
    wire.defaultLastReceivedTime = t;
    client.SendOutgoing(t, false);
  }
  REQUIRE(wire.disconnectCalls.empty());
  REQUIRE(wire.writeTextCalls.size() == 4);
  CAPTURE(wire.writeTextCalls[2], wire.writeTextCalls[3]);
  CHECK(wire.writeTextCalls[2].contains("\"publish\""));
  CHECK(wire.writeTextCalls[3].contains("\"setproperties\""));
  // A server ignores properties on unpublished topics. Verify that the
  // retained topic is still visible after its last publisher goes away.
  net::MockWireConnection pubWire, observer;
  auto pub =
      server.AddClient("publisher", "", false, pubWire, [](uint32_t) {}).second;
  auto sub =
      server.AddClient("observer", "", false, observer, [](uint32_t) {}).second;
  for (const auto& msg : wire.writeTextCalls) {
    server.ProcessIncomingText(pub, "[" + msg + "]");
  }
  ProcessUnpublish(server, pub, 2);
  ProcessSubscribe(server, sub, 1, {"data/second"}, {});
  server.SendOutgoing(sub, 100);
  REQUIRE(observer.writeTextCalls.size() == 1);
  CHECK(observer.writeTextCalls.front().contains("\"retained\":true"));

  // Once replay finishes the other slow publisher uses its normal period.
  for (int t : {700, 800}) {
    messages.clear();
    messages.emplace_back(net::ClientMessage{net::ClientValueMsg{
        1, Value::MakeRaw(std::vector<uint8_t>{1}, t * 1000)}});
    client.HandleLocal(messages);
    client.SendInitial();
    client.SendOutgoing(t, false);
  }
  CHECK(wire.writeBinaryCalls.size() == 1);
  wire.defaultLastReceivedTime = 11'000;
  client.SendOutgoing(11'000, false);
  CHECK(wire.writeBinaryCalls.size() == 2);
}

}  // namespace wpi::nt
