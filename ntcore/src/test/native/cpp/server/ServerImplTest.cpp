// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "server/ServerImpl.hpp"

#include <stddef.h>
#include <stdint.h>

#include <algorithm>
#include <concepts>
#include <functional>
#include <map>
#include <memory>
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
#include "LocalStorage.hpp"
#include "net/ClientImpl.hpp"
#include "net/Message.hpp"
#include "net/WebSocketConnection.hpp"
#include "net/WireDecoder.hpp"
#include "net/WireEncoder.hpp"
#include "wpi/net/WebSocketServer.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Tcp.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/net/uv/util.hpp"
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
                           std::string_view name,
                           std::string_view type = "double") {
  std::vector<net::ClientMessage> msgs;
  msgs.emplace_back(
      net::ClientMessage{net::PublishMsg{pubuid,
                                         std::string{name},
                                         std::string{type},
                                         wpi::util::json::object(),
                                         {}}});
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

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest BatchesCachedValues",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  constexpr int COUNT = 5;
  constexpr int SIZE = 1024 * 1024;
  static_assert(COUNT * SIZE > net::WireConnection::MAX_OUTGOING_BYTES);
  for (int i = 1; i <= COUNT; ++i) {
    PublishLocalRaw(*this, i, SIZE);
  }

  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
  REQUIRE(wire.disconnectCalls.empty());
  auto initial = wire.GetOutgoingSize();
  CHECK(initial < net::WireConnection::MAX_OUTGOING_BYTES);
  wire.defaultReady = false;
  server.SendOutgoing(id, 100);
  CHECK(wire.GetOutgoingSize() == initial);
  CHECK(wire.writeBinaryCalls.empty());

  wire.defaultReady = true;
  for (int i = 2; i <= COUNT + 2; ++i) {
    server.SendOutgoing(id, i * 100);
  }
  REQUIRE(wire.disconnectCalls.empty());
  REQUIRE(wire.writeTextCalls.size() == COUNT);
  REQUIRE(wire.writeBinaryCalls.size() == COUNT);
  for (int i = 0; i < COUNT; ++i) {
    auto [topicId, value] = DecodeServerBinary1(wire.writeBinaryCalls[i]);
    CHECK(wire.writeTextCalls[i] ==
          EncodeText1(net::ServerMessage{
              net::AnnounceMsg{"data/" + std::to_string(i + 1), topicId, "raw",
                               std::nullopt, wpi::util::json::object()}}));
    REQUIRE(value.GetRaw().size() == SIZE);
    CHECK(value.GetRaw().front() == i + 1);
  }
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest BatchesLoopbackSnapshot",
                 "[ntcore][server][websocket]") {
  namespace uv = wpi::net::uv;
  auto version = GENERATE(0x0400, 0x0401);
  CAPTURE(version);
  server.SetLocal(&local, &queue);
  constexpr int COUNT = 8;
  constexpr int SIZE = 1024 * 1024;
  for (int i = 1; i <= COUNT; ++i) {
    PublishLocalRaw(*this, i, SIZE);
  }

  auto loop = uv::Loop::Create();
  auto listener = uv::Tcp::Create(loop);
  auto client = uv::Tcp::Create(loop);
  auto timer = uv::Timer::Create(loop);
  std::shared_ptr<net::WebSocketConnection> wire;
  std::vector<std::vector<uint8_t>> received;
  listener->Bind("127.0.0.1", 0);
  listener->Listen([&] {
    auto http = wpi::net::WebSocketServer::Create(*listener->Accept());
    http->connected.connect([&](std::string_view, auto& ws) {
      wire = std::make_shared<net::WebSocketConnection>(ws, version, logger);
      auto id = server
                    .AddClient("sub", "", true, *wire,
                               [&](uint32_t ms) {
                                 timer->Start(uv::Timer::Time{ms},
                                              uv::Timer::Time{ms});
                               })
                    .second;
      timer->timeout.connect(
          [&, id] { server.SendOutgoing(id, loop->Now().count()); });
      ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
    });
  });
  std::string ip;
  unsigned int port = 0;
  REQUIRE(uv::AddrToName(listener->GetSock(), &ip, &port) == 0);
  client->Connect(ip, port, [&] {
    auto ws = wpi::net::WebSocket::CreateClient(*client, "/test", ip);
    ws->SetMaxMessageSize(2 * SIZE);
    ws->binary.connect([&](auto data, bool) {
      received.emplace_back(data.begin(), data.end());
      if (received.size() == COUNT) {
        loop->Stop();
      }
    });
    ws->closed.connect([&](uint16_t, std::string_view) { loop->Stop(); });
  });
  uv::Timer::SingleShot(loop, uv::Timer::Time{5000}, [&] { loop->Stop(); });
  loop->Run();
  loop->Walk([](auto& handle) { handle.Close(); });
  loop->Run();
  REQUIRE(wire);
  CAPTURE(wire->GetDisconnectReason());
  CHECK_FALSE(wire->OutgoingOverflow());
  REQUIRE(received.size() == COUNT);
  for (int i = 0; i < COUNT; ++i) {
    auto [id, value] = DecodeServerBinary1(received[i]);
    REQUIRE(value.GetRaw().size() == SIZE);
    CHECK(value.GetRaw().front() == i + 1);
  }
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest InitialBatchPlusLiveUpdate",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  // The second and third values must leave room for an update to the first.
  PublishLocalRaw(*this, 1, 1'200'000);
  PublishLocalRaw(*this, 2, 900'000);
  PublishLocalRaw(*this, 3, 1'900'000);
  net::MockWireConnection wire;
  wire.version = 0x0400;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  SECTION("Stage cached values after the previous batch drains") {
    ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
    server.SendOutgoing(id, 100);
  }
  SECTION("Stage cached values on a new subscription") {
    ProcessSubscribe(server, id, 1, {"data/1"}, {});
    server.SendOutgoing(id, 100);
    ProcessSubscribe(server, id, 2, {"data/2", "data/3"}, {});
  }
  REQUIRE(wire.writeBinaryCalls.size() == 1);
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() <= net::WireConnection::MAX_OUTGOING_BYTES / 2);
  SetLocalRawValue(*this, 1, 1'600'000, 4);
  server.SendOutgoing(id, 200);
  server.SendOutgoing(id, 300);
  CHECK(wire.disconnectCalls.empty());
  REQUIRE(wire.writeBinaryCalls.size() == 4);
  std::vector<int> values;
  for (const auto& data : wire.writeBinaryCalls) {
    auto [topic, value] = DecodeServerBinary1(data);
    REQUIRE_FALSE(value.GetRaw().empty());
    values.push_back(value.GetRaw().front());
  }
  CHECK(values == std::vector<int>{1, 2, 4, 3});
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest SnapshotAcrossPeriods",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  bool compact = GENERATE(false, true);
  CAPTURE(compact);
  // Stagger the slow queues so one always has an update waiting.
  for (int i = 1; i <= 3; ++i) {
    queue.msgs.emplace_back(
        net::ClientMessage{net::PublishMsg{i,
                                           "data/" + std::to_string(i),
                                           i == 3 ? "int[]" : "raw",
                                           wpi::util::json::object(),
                                           {}}});
  }
  // The fast value can be tiny or a large array that fits when encoded.
  size_t count = compact ? 300'000 : 1;
  queue.msgs.emplace_back(net::ClientMessage{net::ClientValueMsg{
      3, Value::MakeIntegerArray(std::vector<int64_t>(count, 42), 10'000)}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  net::MockWireConnection wire;
  wire.version = 0x0400;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/1"}, {.periodic = 1.0});
  server.SendOutgoing(id, 1200);
  ProcessSubscribe(server, id, 2, {"data/2"}, {.periodic = 2.0});
  server.SendOutgoing(id, 2600);
  REQUIRE(wire.writeTextCalls.size() == 2);
  auto update = [&](int uid, int t) {
    SetLocalRawValue(*this, uid, compact ? 8 : 1'200'000,
                     static_cast<uint8_t>(t / 100));
  };
  update(1, 2600);
  update(2, 2600);
  ProcessSubscribe(server, id, 3, {"data/3"}, {.periodic = 0.02});
  for (int t = 2620; t <= 14600; t += 20) {
    server.SendOutgoing(id, t);
    if (t == 2640) {
      // The first sweep can drain the backlog. The second must deliver.
      REQUIRE(wire.writeTextCalls.size() == 3);
      bool received = false;
      for (const auto& data : wire.writeBinaryCalls) {
        received |= DecodeServerBinary1(data).second.IsIntegerArray();
      }
      CHECK(received);
    }
    if (t == 2620 || t % 1000 == 200) {
      update(1, t);
    }
    if (t % 2000 == 600) {
      update(2, t);
    }
  }
  REQUIRE(wire.disconnectCalls.empty());
  int slow = 0;
  int fast = 0;
  for (const auto& data : wire.writeBinaryCalls) {
    auto [topic, val] = DecodeServerBinary1(data);
    if (val.IsRaw()) {
      ++slow;
    }
    if (val.IsIntegerArray()) {
      ++fast;
      CHECK(val.GetIntegerArray().size() == count);
    }
  }
  CAPTURE(slow);
  REQUIRE(slow >= 16);
  CHECK(wire.writeTextCalls.size() == 3);
  CHECK(fast == 1);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest AnnouncementBudgetWithLiveTraffic",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  auto publish = [&](int uid, size_t size) {
    queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
        uid,
        "data/" + std::to_string(uid),
        "raw",
        wpi::util::json::object("description", std::string(size, 'x')),
        {}}});
    REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  };
  publish(1, 900'000);
  publish(2, 1'900'000);
  net::MockWireConnection wire;
  wire.version = 0x0400;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  int changed = GENERATE(1, 2);
  CAPTURE(changed);
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = changed == 2, .prefixMatch = true});
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() <= net::WireConnection::MAX_OUTGOING_BYTES / 2);
  // Also exercise an update to the topic whose announcement was deferred.
  SetLocalRawValue(*this, changed, 1'600'000, 1);
  for (int t = 100; t <= 500; t += 100) {
    server.SendOutgoing(id, t);
  }

  CHECK(wire.disconnectCalls.empty());
  REQUIRE(wire.writeTextCalls.size() == 2);
  CHECK(wire.writeTextCalls[0].size() > 900'000);
  CHECK(wire.writeTextCalls[1].size() > 1'900'000);
  REQUIRE(wire.writeBinaryCalls.size() == 1);
  CHECK(DecodeServerBinary1(wire.writeBinaryCalls.front())
            .second.GetRaw()
            .size() == 1'600'000);
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest CoPublisherSnapshotPressure",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection wire;
  wire.version = 0x0400;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  for (int i = 1; i <= 3; ++i) {
    PublishLocalRaw(*this, i, 1'500'000);
    ProcessPublish(server, id, i, "data/" + std::to_string(i), "raw");
  }
  server.SendOutgoing(id, 100);
  REQUIRE(wire.writeTextCalls.size() == 3);
  ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
  REQUIRE(wire.disconnectCalls.empty());
  bool queued = GENERATE(false, true);
  CAPTURE(queued);
  std::vector<net::ClientMessage> updates;
  if (queued) {
    // Fill the immediate processing window before the co-publisher writes.
    for (int i = 0; i < 9; ++i) {
      updates.emplace_back(net::ClientMessage{net::ClientValueMsg{
          1, Value::MakeRaw(std::vector<uint8_t>{99}, 50'000)}});
    }
  }
  // Write in reverse order so the blocked topic is last in the snapshot.
  for (int i : {3, 2}) {
    updates.emplace_back(net::ClientMessage{net::ClientValueMsg{
        i, Value::MakeRaw(std::vector<uint8_t>{99}, 50'000)}});
  }
  wire.defaultReady = false;
  REQUIRE(server.ProcessIncomingBinary(id, EncodeServerBinary(updates)));
  CHECK(wire.stopReadCalls == 1);
  CHECK_FALSE(server.ProcessIncomingMessages(16));
  CHECK_FALSE(server.SendAllOutgoing(150, true));
  CHECK_FALSE(server.ProcessIncomingMessages(16));
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(wire.writeBinaryCalls.empty());
  CHECK(wire.startReadCalls == 0);

  wire.defaultReady = true;
  REQUIRE(server.SendAllOutgoing(200, true));
  CHECK_FALSE(server.ProcessIncomingMessages(16));
  CHECK(wire.startReadCalls == 0);
  REQUIRE(server.SendOutgoing(id, 300));
  if (server.ProcessIncomingMessages(16)) {
    CHECK_FALSE(server.ProcessIncomingMessages(16));
  }
  CHECK_FALSE(server.SendOutgoing(id, 400));
  CHECK(wire.disconnectCalls.empty());
  CHECK(wire.startReadCalls == 1);
  REQUIRE(wire.writeBinaryCalls.size() == 3);
  size_t index = 0;
  for (int expected : {1, 3, 2}) {
    auto [topic, val] = DecodeServerBinary1(wire.writeBinaryCalls[index++]);
    REQUIRE(val.GetRaw().size() == 1'500'000);
    CHECK(val.GetRaw().front() == expected);
  }

  // The queued writes must still reach the cache without being echoed.
  net::MockWireConnection observer;
  auto observerId =
      server.AddClient("observer", "", false, observer, [](uint32_t) {}).second;
  ProcessSubscribe(server, observerId, 1, {"data/2", "data/3"}, {});
  server.SendOutgoing(observerId, 700);
  REQUIRE(observer.writeBinaryCalls.size() == 2);
  for (const auto& data : observer.writeBinaryCalls) {
    auto [topic, val] = DecodeServerBinary1(data);
    REQUIRE(val.GetRaw().size() == 1);
    CHECK(val.GetRaw().front() == 99);
  }
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest RemoteStartupPublishReplies",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection clientWire, serverWire;
  SetPeriodicRecorder clientClock, serverClock;
  auto id = server
                .AddClient("publisher", "", false, serverWire,
                           serverClock.AsStdFunction())
                .second;
  bool synced = false;
  net::ClientImpl client{0,
                         clientWire,
                         false,
                         logger,
                         [&](int64_t, int64_t, bool valid) { synced = valid; },
                         clientClock.AsStdFunction()};
  std::vector<net::ClientMessage> messages;
  for (int i = 1; i <= 3; ++i) {
    messages.emplace_back(net::ClientMessage{net::PublishMsg{
        i, "data/" + std::to_string(i), "raw",
        wpi::util::json::object("description", std::string(1'500'000, 'x')),
        PubSubOptions{.periodic = 0.02}}});
  }
  client.HandleLocal(messages);
  server.ProcessIncomingBinary(id, clientWire.sendBinaryCalls.at(0));
  client.ProcessIncomingBinary(1, serverWire.sendBinaryCalls.at(0));
  REQUIRE(synced);
  REQUIRE(clientClock.calls.back() == 20);
  REQUIRE(serverClock.calls.back() == 200);
  bool blocked = GENERATE(false, true);
  CAPTURE(blocked);
  serverWire.defaultReady = !blocked;
  size_t sent = 0;
  for (int t = 20; t <= 60; t += 20) {
    if (client.CanReadLocal()) {
      client.SendInitial();
    }
    client.SendOutgoing(t, false);
    REQUIRE(clientWire.writeTextCalls.size() == sent + 1);
    server.ProcessIncomingText(
        id, "[" + clientWire.writeTextCalls.at(sent++) + "]");
    CAPTURE(t);
    REQUIRE(clientWire.disconnectCalls.empty());
    REQUIRE(serverWire.disconnectCalls.empty());
  }
  if (blocked) {
    REQUIRE(serverWire.writeTextCalls.empty());
    REQUIRE(serverWire.stopReadCalls == 1);
    CHECK_FALSE(server.ProcessIncomingMessages(16));
    serverWire.defaultReady = true;
  }
  for (int t = 200; t <= 800; t += 200) {
    if (server.SendOutgoing(id, t)) {
      if (server.ProcessIncomingMessages(16)) {
        CHECK_FALSE(server.ProcessIncomingMessages(16));
      }
    }
  }
  CHECK(serverWire.disconnectCalls.empty());
  REQUIRE(serverWire.writeTextCalls.size() == 3);
  for (int i = 0; i < 3; ++i) {
    CHECK(serverWire.writeTextCalls[i].contains("\"pubuid\":" +
                                                std::to_string(i + 1)));
  }
  if (blocked) {
    CHECK(serverWire.startReadCalls == 1);
  }
  CHECK(serverWire.GetOutgoingSize() == 0);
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

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest PausedCoPublisherHeartbeat",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection wire;
  wire.version = 0x0401;
  wire.defaultLastReceivedTime = 1000;
  SetPeriodicRecorder clock;
  auto id =
      server.AddClient("sub", "", false, wire, clock.AsStdFunction()).second;
  for (int i = 1; i <= 9; ++i) {
    PublishLocalRaw(*this, i, 1'200'000);
    ProcessPublish(server, id, i, "data/" + std::to_string(i), "raw");
  }
  server.SendOutgoing(id, 1000);
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.periodic = 0.2, .prefixMatch = true});
  REQUIRE(clock.calls.back() == 200);
  std::vector<net::ClientMessage> updates;
  for (int i = 2; i <= 9; ++i) {
    updates.emplace_back(net::ClientMessage{net::ClientValueMsg{
        i, Value::MakeRaw(std::vector<uint8_t>{99}, 150'000)}});
  }
  REQUIRE(server.ProcessIncomingBinary(id, EncodeServerBinary(updates)));
  REQUIRE_FALSE(server.ProcessIncomingMessages(16));
  REQUIRE(wire.stopReadCalls == 1);
  for (int t = 1200; t <= 2800; t += 200) {
    // The socket can't consume any pong until reads have restarted.
    if (server.SendOutgoing(id, t)) {
      if (server.ProcessIncomingMessages(16)) {
        CHECK_FALSE(server.ProcessIncomingMessages(16));
      }
    }
    CAPTURE(t);
    REQUIRE(wire.disconnectCalls.empty());
  }
  CHECK(wire.writeBinaryCalls.size() == 9);
  CHECK(wire.startReadCalls == 1);

  // With no data after reads resume, the normal timeout still applies.
  server.SendOutgoing(id, 4000);
  REQUIRE(wire.disconnectCalls.size() == 1);
  CHECK(wire.disconnectCalls.front() == "connection timed out");
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest CoPublisherHeartbeatWebSocket",
                 "[ntcore][server][websocket]") {
  namespace uv = wpi::net::uv;
  server.SetLocal(&local, &queue);
  constexpr int COUNT = 9;
  std::vector<net::ClientMessage> changes;
  for (int i = 1; i <= COUNT; ++i) {
    PublishLocalRaw(*this, i, 1'200'000);
    if (i > 1) {
      changes.emplace_back(net::ClientMessage{net::ClientValueMsg{
          i, Value::MakeRaw(std::vector<uint8_t>{99}, 150'000)}});
    }
  }
  auto data = EncodeServerBinary(changes);
  auto loop = uv::Loop::Create();
  auto listener = uv::Tcp::Create(loop);
  auto client = uv::Tcp::Create(loop);
  auto timer = uv::Timer::Create(loop);
  std::shared_ptr<net::WebSocketConnection> wire;
  int received = 0;
  int pings = 0;
  int pongs = 0;
  listener->Bind("127.0.0.1", 0);
  listener->Listen([&] {
    auto http = wpi::net::WebSocketServer::Create(*listener->Accept());
    http->connected.connect([&](std::string_view, auto& ws) {
      wire = std::make_shared<net::WebSocketConnection>(ws, 0x0401, logger);
      auto id = server
                    .AddClient("sub", "", false, *wire,
                               [&](uint32_t ms) {
                                 timer->Start(uv::Timer::Time{ms},
                                              uv::Timer::Time{ms});
                               })
                    .second;
      for (int i = 1; i <= COUNT; ++i) {
        ProcessPublish(server, id, i, "data/" + std::to_string(i), "raw");
      }
      timer->timeout.connect([&, id] {
        if (server.SendOutgoing(id, loop->Now().count())) {
          if (server.ProcessIncomingMessages(16)) {
            CHECK_FALSE(server.ProcessIncomingMessages(16));
          }
        }
      });
      ws.pong.connect([&](auto) {
        ++pongs;
        if (received == COUNT) {
          loop->Stop();
        }
      });
      ws.binary.connect([&, id](auto bytes, bool) {
        ProcessSubscribe(server, id, 1, {"data/"},
                         {.periodic = 0.2, .prefixMatch = true});
        if (server.ProcessIncomingBinary(id, bytes)) {
          CHECK_FALSE(server.ProcessIncomingMessages(16));
        }
      });
    });
  });
  std::string ip;
  unsigned int port = 0;
  REQUIRE(uv::AddrToName(listener->GetSock(), &ip, &port) == 0);
  client->Connect(ip, port, [&] {
    auto ws = wpi::net::WebSocket::CreateClient(*client, "/test", ip);
    ws->SetMaxMessageSize(2 * 1024 * 1024);
    ws->open.connect([&, s = ws.get()](std::string_view) {
      s->SendBinary({{data}}, [](auto, uv::Error) {});
    });
    ws->ping.connect([&](auto) { ++pings; });
    ws->binary.connect([&](auto, bool) {
      if (++received == COUNT && pongs > 0) {
        loop->Stop();
      }
    });
    ws->closed.connect([&](uint16_t, std::string_view) { loop->Stop(); });
  });
  uv::Timer::SingleShot(loop, uv::Timer::Time{5000}, [&] { loop->Stop(); });
  loop->Run();
  loop->Walk([](auto& handle) { handle.Close(); });
  loop->Run();
  REQUIRE(wire);
  CAPTURE(received, pings, pongs, wire->GetDisconnectReason());
  REQUIRE(wire->GetDisconnectReason().empty());
  CHECK(received == COUNT);
  CHECK(pongs > 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest InitialBatchAndHeartbeat",
                 "[ntcore][server][websocket]") {
  namespace uv = wpi::net::uv;
  enum class Mode { REMOTE, LOOPBACK, BUSY_LOOPBACK, SEND_ALL };
  auto mode = GENERATE(Mode::REMOTE, Mode::LOOPBACK, Mode::BUSY_LOOPBACK,
                       Mode::SEND_ALL);
  CAPTURE(mode);
  bool sendAll = mode == Mode::SEND_ALL;
  int expected = sendAll ? 3 : 2;
  server.SetLocal(&local, &queue);
  constexpr size_t SIZE = 2'097'000;
  net::MockWireConnection publisher;
  auto pubId =
      server.AddClient("publisher", "", false, publisher, [](uint32_t) {})
          .second;
  ProcessPublish(server, pubId, 1, "data/1", "raw");
  ProcessPublish(server, pubId, 2, "data/2", "raw");
  ProcessValue(server, pubId, 1,
               Value::MakeRaw(std::vector<uint8_t>(SIZE, 1), 10'000));
  if (sendAll) {
    ProcessValue(server, pubId, 2,
                 Value::MakeRaw(std::vector<uint8_t>(SIZE, 2), 10'000));
  }
  auto loop = uv::Loop::Create();
  auto listener = uv::Tcp::Create(loop);
  auto client = uv::Tcp::Create(loop);
  std::shared_ptr<net::WebSocketConnection> wire;
  auto timer = uv::Timer::Create(loop);
  size_t staged = 0;
  size_t live = 0;
  net::MockServerMessageHandler receiver;
  std::map<std::string, std::vector<int>> updates;
  int received = 0;
  bool pingReceived = false;
  listener->Bind("127.0.0.1", 0);
  listener->Listen([&] {
    auto http = wpi::net::WebSocketServer::Create(*listener->Accept());
    http->connected.connect([&](std::string_view, auto& ws) {
      wire = std::make_shared<net::WebSocketConnection>(ws, 0x0401, logger);
      auto id = server
                    .AddClient("sub", "", mode != Mode::REMOTE, *wire,
                               [](uint32_t) {})
                    .second;
      // Hold back snapshots so the live update arrives during replay.
      // A sendAll update must follow its own topic's snapshot.
      constexpr size_t BUSY = 64 * 1024;
      if (mode == Mode::BUSY_LOOPBACK || sendAll) {
        REQUIRE(wire->ReserveOutgoing(BUSY));
      }
      ProcessSubscribe(server, id, 1, {"data/"},
                       {.sendAll = sendAll, .prefixMatch = true});
      if (mode == Mode::BUSY_LOOPBACK || sendAll) {
        wire->ReleaseOutgoing(BUSY);
      }
      staged = wire->GetOutgoingSize();
      ProcessValue(
          server, pubId, 2,
          Value::MakeRaw(std::vector<uint8_t>(SIZE, expected), 20'000));
      live = wire->GetOutgoingSize();
      timer->timeout.connect(
          [&, id] { server.SendOutgoing(id, loop->Now().count()); });
      timer->Start(uv::Timer::Time{0}, uv::Timer::Time{100});
    });
  });
  std::string ip;
  unsigned int port = 0;
  REQUIRE(uv::AddrToName(listener->GetSock(), &ip, &port) == 0);
  client->Connect(ip, port, [&] {
    auto ws = wpi::net::WebSocket::CreateClient(*client, "/test", ip);
    ws->SetMaxMessageSize(2 * 1024 * 1024);
    ws->text.connect([&](std::string_view data, bool) {
      net::WireDecodeText(data, receiver, logger);
    });
    ws->binary.connect([&](auto data, bool) {
      auto [topic, value] = DecodeServerBinary1(data);
      REQUIRE(value.GetRaw().size() == SIZE);
      auto& announcements = receiver.announceCalls;
      auto it = std::find_if(announcements.begin(), announcements.end(),
                             [&](const auto& msg) { return msg.id == topic; });
      REQUIRE(it != announcements.end());
      updates[it->name].push_back(value.GetRaw().front());
      ++received;
      if (received == expected && pingReceived) {
        loop->Stop();
      }
    });
    ws->ping.connect([&](auto) {
      pingReceived = true;
      if (received == expected) {
        loop->Stop();
      }
    });
    ws->closed.connect([&](uint16_t, std::string_view) { loop->Stop(); });
  });
  uv::Timer::SingleShot(loop, uv::Timer::Time{5000}, [&] { loop->Stop(); });
  loop->Run();
  loop->Walk([](auto& handle) { handle.Close(); });
  loop->Run();
  REQUIRE(wire);
  CAPTURE(staged, live, wire->GetDisconnectReason());
  REQUIRE(staged < net::WireConnection::MAX_OUTGOING_BYTES / 2);
  REQUIRE(live < net::WireConnection::MAX_OUTGOING_BYTES);
  REQUIRE_FALSE(wire->OutgoingOverflow());
  CHECK(updates["data/1"] == std::vector<int>{1});
  if (sendAll) {
    CHECK(updates["data/2"] == std::vector<int>{2, 3});
  } else {
    CHECK(updates["data/2"] == std::vector<int>{2});
  }
  CHECK(pingReceived);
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

static void PublishEventTopic(ServerImplTest& test, int uid,
                              std::string type = "raw") {
  // The first announcement leaves too little space in the initial batch
  // for any of the subsequent announcements.
  auto props = wpi::util::json::object(
      "description", std::string(uid == 1 ? 900'000 : 1'900'000, 'x'));
  if (uid != 1) {
    props["cached"] = false;
  }
  test.queue.msgs.emplace_back(
      net::ClientMessage{net::PublishMsg{uid,
                                         "data/" + std::to_string(uid),
                                         std::move(type),
                                         std::move(props),
                                         {}}});
  REQUIRE_FALSE(test.server.ProcessLocalMessages(UINT_MAX));
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest DeferredAnnouncementWithUncachedEvent",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  REQUIRE(wire.disconnectCalls.empty());
  enum class Scenario { READY, BLOCKED, REPLACE, REMOVE, TOPICS_ONLY };
  auto scenario =
      GENERATE(Scenario::READY, Scenario::BLOCKED, Scenario::REPLACE,
               Scenario::REMOVE, Scenario::TOPICS_ONLY);
  CAPTURE(scenario);
  wire.defaultReady = scenario == Scenario::READY;
  size_t before = wire.GetOutgoingSize();
  SetLocalRawValue(*this, 2, 1'600'000, 1);
  REQUIRE(wire.disconnectCalls.empty());
  if (!wire.defaultReady) {
    server.SendOutgoing(id, 100);
    CHECK(wire.writeTextCalls.empty());
    CHECK(wire.writeBinaryCalls.empty());
    CHECK(wire.GetOutgoingSize() >= before + 1'600'000);
    if (scenario == Scenario::REPLACE) {
      // Replacing a pending event must credit the old payload.
      SetLocalRawValue(*this, 2, 1'600'000, 3);
      SetLocalRawValue(*this, 2, 1'600'000, 4);
      REQUIRE(wire.disconnectCalls.empty());
    }
    if (scenario == Scenario::REMOVE) {
      queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
      REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
      REQUIRE(wire.GetOutgoingSize() == before);
      PublishLocalRaw(*this, 2, 8);
    }
    if (scenario == Scenario::TOPICS_ONLY) {
      ProcessSubscribe(server, id, 1, {"data/"},
                       {.topicsOnly = true, .prefixMatch = true});
    }
    wire.defaultReady = true;
  }
  for (int t = 200; t <= 500; t += 100) {
    server.SendOutgoing(id, t);
  }
  REQUIRE(wire.writeTextCalls.size() == 2);
  CHECK(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() == 0);
  if (scenario == Scenario::TOPICS_ONLY) {
    CHECK(wire.writeBinaryCalls.empty());
    return;
  }
  REQUIRE(wire.writeBinaryCalls.size() == 1);
  auto [topic, value] = DecodeServerBinary1(wire.writeBinaryCalls.front());
  net::MockServerMessageHandler receiver;
  net::WireDecodeText("[" + wire.writeTextCalls[1] + "]", receiver, logger);
  REQUIRE(receiver.announceCalls.size() == 1);
  CHECK(receiver.announceCalls[0].name == "data/2");
  CHECK(receiver.announceCalls[0].id == topic);
  if (scenario == Scenario::REMOVE) {
    REQUIRE(value.GetRaw().size() == 8);
    CHECK(value.GetRaw().front() == 2);
  } else {
    REQUIRE(value.GetRaw().size() == 1'600'000);
    CHECK(value.GetRaw().front() == (scenario == Scenario::REPLACE ? 4 : 1));
  }
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest EnableCachingDuringDeferredEvent",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  bool sendAll = GENERATE(false, true);
  CAPTURE(sendAll);
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = sendAll, .prefixMatch = true});
  SetLocalRawValue(*this, 2, 8, 1);
  queue.msgs.emplace_back(net::ClientMessage{net::SetPropertiesMsg{
      "data/2", wpi::util::json::object("cached", true)}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  SetLocalRawValue(*this, 2, 8, 2);
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  CHECK(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() == 0);
  REQUIRE(wire.writeTextCalls.size() == 2);
  std::vector<int> updates;
  for (const auto& data : wire.writeBinaryCalls) {
    updates.emplace_back(DecodeServerBinary1(data).second.GetRaw().front());
  }
  CHECK(updates == std::vector<int>{1, 2});
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DisableCachingDuringSnapshot",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  bool sendAll = GENERATE(false, true);
  bool deferredAnnounce = GENERATE(false, true);
  CAPTURE(sendAll, deferredAnnounce);
  auto setCached = [&](bool cached) {
    queue.msgs.emplace_back(net::ClientMessage{net::SetPropertiesMsg{
        "data/2", wpi::util::json::object("cached", cached)}});
    REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  };
  if (deferredAnnounce) {
    PublishEventTopic(*this, 1);
    PublishEventTopic(*this, 2);
    setCached(true);
    SetLocalRawValue(*this, 2, 8, 2);
  } else {
    PublishLocalRaw(*this, 1, 1'200'000);
    PublishLocalRaw(*this, 2, 8);
  }
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = sendAll, .prefixMatch = true});
  // The initial value belongs to this subscription even though the cache
  // is cleared before the first send.
  setCached(false);
  wire.onWriteBinary = [&](auto) {
    CHECK(wire.writeTextCalls.size() == 2);
    return 0;
  };
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() == 0);
  REQUIRE(wire.writeTextCalls.size() == (deferredAnnounce ? 2u : 3u));
  CHECK(wire.writeTextCalls.back().contains("\"cached\":false"));
  REQUIRE(wire.writeBinaryCalls.size() == (deferredAnnounce ? 1u : 2u));
  auto [topic, value] = DecodeServerBinary1(wire.writeBinaryCalls.back());
  REQUIRE(value.GetRaw().size() == 8);
  CHECK(value.GetRaw().front() == 2);

  // A later subscriber must not receive the discarded cache entry.
  net::MockWireConnection late;
  auto lateId =
      server.AddClient("late", "", false, late, [](uint32_t) {}).second;
  ProcessSubscribe(server, lateId, 1, {"data/2"}, {});
  server.SendOutgoing(lateId, 700);
  CHECK(late.writeTextCalls.size() == 1);
  CHECK(late.writeBinaryCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest UnpublishDuringInitialAnnouncement",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  bool blocked = GENERATE(false, true);
  CAPTURE(blocked);
  wire.defaultReady = !blocked;
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  // This topic existed before subscribe, but the event arrived afterwards.
  SetLocalRawValue(*this, 2, 8, 2);
  wire.onWriteBinary = [&](auto) {
    CHECK(wire.writeTextCalls.size() == 2);
    return 0;
  };
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  wire.defaultReady = true;
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  CHECK(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() == 0);
  REQUIRE(wire.writeTextCalls.size() == 3);
  REQUIRE(wire.writeBinaryCalls.size() == 1);
  auto [topic, value] = DecodeServerBinary1(wire.writeBinaryCalls.front());
  REQUIRE(value.GetRaw().size() == 8);
  CHECK(value.GetRaw().front() == 2);
  net::MockServerMessageHandler receiver;
  net::WireDecodeText("[" + wire.writeTextCalls[1] + "]", receiver, logger);
  REQUIRE(receiver.announceCalls.size() == 1);
  CHECK(receiver.announceCalls.front().id == topic);
  CHECK(receiver.announceCalls.front().name == "data/2");
  CHECK(wire.writeTextCalls.back() ==
        EncodeText1(net::ServerMessage{net::UnannounceMsg{"data/2", topic}}));
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest TwoDeferredEventTopics",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  for (int uid : {1, 2, 3}) {
    PublishEventTopic(*this, uid);
  }
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
  // Both events fit, but neither announcement fits alongside both events.
  SetLocalRawValue(*this, 2, 1'250'000, 2);
  SetLocalRawValue(*this, 3, 1'250'000, 3);
  REQUIRE(wire.disconnectCalls.empty());
  bool retry = GENERATE(false, true);
  CAPTURE(retry);
  if (retry) {
    // Accept the first batch, then reject the first deferred announcement.
    wire.writeTextReturns = {0, 1};
  }
  server.SendOutgoing(id, 100);
  REQUIRE(wire.disconnectCalls.empty());
  if (retry) {
    CHECK(wire.GetOutgoingSize() >= 2'500'000);
    CHECK(wire.writeBinaryCalls.empty());
  }
  for (int t = 200; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() == 0);
  size_t firstEvent = retry ? 2 : 1;
  REQUIRE(wire.writeTextCalls.size() == firstEvent + 2);
  if (retry) {
    CHECK(wire.writeTextCalls[1] == wire.writeTextCalls[2]);
  }
  REQUIRE(wire.writeBinaryCalls.size() == 2);
  for (size_t i = 0; i < 2; ++i) {
    auto [topic, value] = DecodeServerBinary1(wire.writeBinaryCalls[i]);
    REQUIRE(value.GetRaw().size() == 1'250'000);
    net::MockServerMessageHandler receiver;
    net::WireDecodeText("[" + wire.writeTextCalls[firstEvent + i] + "]",
                        receiver, logger);
    REQUIRE(receiver.announceCalls.size() == 1);
    CHECK(receiver.announceCalls.front().id == topic);
    CHECK(receiver.announceCalls.front().name ==
          "data/" + std::to_string(value.GetRaw().front()));
  }
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DeleteWithDeferredEvents",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
  for (int uid : {1, 2, 3}) {
    PublishEventTopic(*this, uid);
  }
  wire.onWriteBinary = [&](auto) {
    // The first event must precede its unannounce.
    if (wire.writeBinaryCalls.size() == 1) {
      CHECK(wire.writeTextCalls.size() == 2);
    }
    return 0;
  };
  // The two held values leave too little room to queue either announcement.
  SetLocalRawValue(*this, 2, 1'250'000, 2);
  SetLocalRawValue(*this, 3, 1'250'000, 3);
  REQUIRE(wire.disconnectCalls.empty());
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  REQUIRE(wire.disconnectCalls.empty());
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  CHECK(wire.GetOutgoingSize() == 0);
  REQUIRE(wire.writeTextCalls.size() == 4);
  REQUIRE(wire.writeBinaryCalls.size() == 2);
  net::MockServerMessageHandler receiver;
  for (const auto& text : wire.writeTextCalls) {
    net::WireDecodeText("[" + text + "]", receiver, logger);
  }
  REQUIRE(receiver.announceCalls.size() == 3);
  for (int i = 0; i < 2; ++i) {
    auto [topic, value] = DecodeServerBinary1(wire.writeBinaryCalls[i]);
    CHECK(topic == receiver.announceCalls[i + 1].id);
    CHECK(receiver.announceCalls[i + 1].name ==
          "data/" + std::to_string(i + 2));
    REQUIRE(value.GetRaw().size() == 1'250'000);
    CHECK(value.GetRaw().front() == i + 2);
  }
  CHECK(wire.writeTextCalls[2] ==
        EncodeText1(net::ServerMessage{
            net::UnannounceMsg{"data/2", receiver.announceCalls[1].id}}));
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest CompactDeferredUncachedArray",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  bool loopback = GENERATE(false, true);
  CAPTURE(loopback);
  net::MockWireConnection publisher, subscriber;
  if (loopback) {
    // Hold an immediate write in flight instead of queuing a first batch.
    REQUIRE(subscriber.ReserveOutgoing(900'000));
  } else {
    PublishEventTopic(*this, 1);
  }
  PublishEventTopic(*this, 2, "int[]");
  auto pub =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto sub =
      server.AddClient("sub", "", loopback, subscriber, [](uint32_t) {}).second;
  ProcessPublish(server, pub, 2, "data/2", "int[]");
  server.SendOutgoing(pub, 100);
  ProcessSubscribe(server, sub, 1, {"data/"}, {.prefixMatch = true});

  // The decoded array and the pending batch exceed the connection budget.
  // Its compact representation leaves room for the announcement as well.
  auto held = subscriber.GetOutgoingSize();
  auto value =
      Value::MakeIntegerArray(std::vector<int64_t>(450'000, 42), 10'000);
  REQUIRE(held + value.size() > net::WireConnection::MAX_OUTGOING_BYTES);
  auto frame = EncodeServerBinary(
      std::vector{net::ClientMessage{net::ClientValueMsg{2, value}}});
  REQUIRE(frame.size() < 2 * 1024 * 1024);
  server.ProcessIncomingBinary(pub, frame);
  REQUIRE(publisher.disconnectCalls.empty());
  REQUIRE(subscriber.disconnectCalls.empty());
  auto charged = subscriber.GetOutgoingSize();
  CHECK(charged > held);
  CHECK(charged < net::WireConnection::MAX_OUTGOING_BYTES / 2);

  // An older update must not replace the pending encoded value.
  ProcessValue(server, pub, 2, Value::MakeIntegerArray({1}, 5'000));
  CHECK(subscriber.GetOutgoingSize() == charged);
  if (loopback) {
    subscriber.ReleaseOutgoing(held);
  }
  for (int t = 200; t <= 600; t += 100) {
    server.SendOutgoing(sub, t);
  }
  REQUIRE(subscriber.disconnectCalls.empty());
  // Held events use retryable writes on both remote and loopback connections.
  const auto& sent = subscriber.writeBinaryCalls;
  REQUIRE(sent.size() == 1);
  auto [topic, received] = DecodeServerBinary1(sent.front());
  CHECK(received.time() == value.time());
  CHECK(received == value);
  CHECK(subscriber.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest DeferredCoPublisherAnnouncement",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  bool blocked = GENERATE(false, true);
  bool event = GENERATE(false, true);
  CAPTURE(blocked, event);
  wire.defaultReady = !blocked;
  MockListenerStorage listeners;
  LocalStorage peer{0, listeners, logger};
  auto topic = peer.GetTopic("data/2");
  REQUIRE(peer.Subscribe(topic, NT_RAW, "raw", {}) != 0);
  ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
  if (event) {
    SetLocalRawValue(*this, 2, 8, 1);
  }
  // The ordinary announcement and the publish reply cannot both fit in
  // the queue alongside the first topic. The client needs both messages.
  auto pub = peer.Publish(topic, NT_RAW, "raw", wpi::util::json::object(), {});
  REQUIRE(pub != 0);
  int uid = Handle{pub}.GetIndex();
  ProcessPublish(server, id, uid, "data/2", "raw");
  REQUIRE(wire.disconnectCalls.empty());
  wire.defaultReady = true;
  for (int t = 100; t <= 600; t += 100) {
    if (server.SendOutgoing(id, t)) {
      if (server.ProcessIncomingMessages(16)) {
        REQUIRE_FALSE(server.ProcessIncomingMessages(16));
      }
    }
  }
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() == 0);
  CHECK(wire.writeBinaryCalls.size() == (event ? 1u : 0u));
  for (const auto& msg : wire.writeTextCalls) {
    net::WireDecodeText("[" + msg + "]", peer, logger);
  }
  CHECK_FALSE(peer.GetTopicCached(topic));
  peer.Unpublish(pub);
  ProcessUnpublish(server, id, uid);
  CHECK(peer.GetTopicExists(topic));
  REQUIRE(wire.writeTextCalls.size() == 3);
  net::MockServerMessageHandler receiver;
  net::WireDecodeText("[" + wire.writeTextCalls.back() + "]", receiver, logger);
  REQUIRE(receiver.announceCalls.size() == 1);
  CHECK(receiver.announceCalls.front().pubuid == uid);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest PublishDuringDeferredEvent",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  SetLocalRawValue(*this, 2, 8, 1);
  bool drainFirst = GENERATE(true, false);
  CAPTURE(drainFirst);
  if (drainFirst) {
    server.SendOutgoing(id, 100);
    server.SendOutgoing(id, 200);
  }
  // The subscriber's own write must not let the next external event
  // overtake the one still waiting for an announcement.
  ProcessPublish(server, id, 7, "data/2", "raw");
  ProcessValue(server, id, 7,
               Value::MakeRaw(std::vector<uint8_t>(8, 2), 20'000));
  SetLocalRawValue(*this, 2, 8, 3);
  for (int t = 300; t <= 800; t += 100) {
    server.SendOutgoing(id, t);
  }
  REQUIRE(wire.disconnectCalls.empty());
  REQUIRE(wire.GetOutgoingSize() == 0);
  std::vector<int> updates;
  for (const auto& data : wire.writeBinaryCalls) {
    updates.emplace_back(DecodeServerBinary1(data).second.GetRaw().front());
  }
  CHECK(updates == std::vector<int>{1, 3});
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DeferredCachedSendAll",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  queue.msgs.emplace_back(net::ClientMessage{net::SetPropertiesMsg{
      "data/2", wpi::util::json::object("cached", true)}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  bool hasSnapshot = GENERATE(false, true);
  CAPTURE(hasSnapshot);
  if (hasSnapshot) {
    SetLocalRawValue(*this, 2, 8, 1);
  }
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  if (!hasSnapshot) {
    SetLocalRawValue(*this, 2, 8, 1);
  }
  SetLocalRawValue(*this, 2, 8, 2);
  SetLocalRawValue(*this, 2, 8, 3);
  // The announcement cannot fit, but the values are below the threshold
  // for coalescing a sendAll subscription.
  REQUIRE(wire.GetOutgoingSize() < 1024 * 1024);
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  REQUIRE(wire.disconnectCalls.empty());
  REQUIRE(wire.GetOutgoingSize() == 0);
  REQUIRE(wire.writeTextCalls.size() == 2);
  std::vector<int> updates;
  for (const auto& data : wire.writeBinaryCalls) {
    updates.push_back(DecodeServerBinary1(data).second.GetRaw().front());
  }
  CHECK(updates == std::vector<int>{1, 2, 3});
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest SendAllAcrossCacheChange",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  SetLocalRawValue(*this, 2, 8, 1);
  bool enableCaching = GENERATE(false, true);
  bool shrink = GENERATE(false, true);
  CAPTURE(enableCaching, shrink);
  // Exercise both a still-deferred announcement and one that now fits.
  auto props = wpi::util::json::object("cached", enableCaching);
  if (shrink) {
    props["description"] = "small";
  }
  queue.msgs.emplace_back(
      net::ClientMessage{net::SetPropertiesMsg{"data/2", std::move(props)}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  SetLocalRawValue(*this, 2, 8, 2);
  SetLocalRawValue(*this, 2, 8, 3);
  REQUIRE(wire.GetOutgoingSize() < 1024 * 1024);
  for (int t = 300; t <= 800; t += 100) {
    server.SendOutgoing(id, t);
  }
  REQUIRE(wire.disconnectCalls.empty());
  REQUIRE(wire.GetOutgoingSize() == 0);
  std::vector<int> updates;
  for (const auto& data : wire.writeBinaryCalls) {
    updates.emplace_back(DecodeServerBinary1(data).second.GetRaw().front());
  }
  CHECK(updates == std::vector<int>{1, 2, 3});
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ShortLivedTopicDuringReplay",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  enum class Mode { CACHED, UNCACHED, TOPICS_ONLY, UNSUBSCRIBED };
  auto mode = GENERATE(Mode::CACHED, Mode::UNCACHED, Mode::TOPICS_ONLY,
                       Mode::UNSUBSCRIBED);
  bool blocked = GENERATE(false, true);
  CAPTURE(mode, blocked);
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = true,
                    .topicsOnly = mode == Mode::TOPICS_ONLY,
                    .prefixMatch = true});
  server.SendOutgoing(id, 100);
  wire.defaultReady = !blocked;

  wire.onWriteBinary = [&](auto) {
    CHECK(wire.writeTextCalls.size() == 2);
    return 0;
  };
  // Fill the first batch, then create and delete a matching topic before
  // the next send. Its ID must still be announced before the value.
  queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
      1,
      "data/1",
      "raw",
      wpi::util::json::object("description", std::string(1'100'000, 'x')),
      {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  if (mode == Mode::UNCACHED) {
    PublishEventTopic(*this, 2);
    SetLocalRawValue(*this, 2, 8, 2);
  } else {
    PublishLocalRaw(*this, 2, 8);
  }
  if (mode == Mode::UNSUBSCRIBED) {
    ProcessUnsubscribe(server, id, 1);
  }
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  if (blocked) {
    CHECK(wire.writeTextCalls.empty());
    CHECK(wire.writeBinaryCalls.empty());
    wire.defaultReady = true;
  }
  for (int t = 200; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(wire.GetOutgoingSize() == 0);
  if (mode == Mode::UNSUBSCRIBED) {
    CHECK(wire.writeTextCalls.size() == 1);
    CHECK(wire.writeBinaryCalls.empty());
    return;
  }
  REQUIRE(wire.writeTextCalls.size() == 3);
  net::MockServerMessageHandler receiver;
  net::WireDecodeText("[" + wire.writeTextCalls[1] + "]", receiver, logger);
  REQUIRE(receiver.announceCalls.size() == 1);
  auto& announcement = receiver.announceCalls.front();
  CHECK(announcement.name == "data/2");
  CHECK(wire.writeTextCalls[2] ==
        EncodeText1(
            net::ServerMessage{net::UnannounceMsg{"data/2", announcement.id}}));
  if (mode == Mode::TOPICS_ONLY) {
    CHECK(wire.writeBinaryCalls.empty());
  } else {
    REQUIRE(wire.writeBinaryCalls.size() == 1);
    auto [topic, value] = DecodeServerBinary1(wire.writeBinaryCalls.front());
    CHECK(topic == announcement.id);
    REQUIRE(value.GetRaw().size() == 8);
    CHECK(value.GetRaw().front() == 2);
  }
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ReplayToExistingSubscriber",
                 "[ntcore][server]") {
  net::MockWireConnection publisher, subscriber;
  auto pub =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto sub =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  auto subscribe = [&] {
    ProcessSubscribe(server, sub, 1, {"data/"},
                     {.periodic = 0.2, .prefixMatch = true});
  };
  bool alreadySubscribed = GENERATE(false, true);
  bool blocked = GENERATE(false, true);
  CAPTURE(alreadySubscribed, blocked);
  subscriber.defaultReady = !blocked;
  if (alreadySubscribed) {
    subscribe();
  }
  for (int uid = 1; uid <= 3; ++uid) {
    auto props =
        wpi::util::json::object("description", std::string(1'500'000, 'x'));
    auto frame = EncodeText(std::vector{net::ClientMessage{net::PublishMsg{
        uid, "data/" + std::to_string(uid), "raw", std::move(props), {}}}});
    REQUIRE(frame.size() < 2 * 1024 * 1024);
    server.ProcessIncomingText(pub, frame);
    ProcessValue(server, pub, uid,
                 Value::MakeRaw(std::vector<uint8_t>(8, uid), 10'000));
    CAPTURE(uid);
    REQUIRE(publisher.disconnectCalls.empty());
    REQUIRE(subscriber.disconnectCalls.empty());
  }
  if (!alreadySubscribed) {
    subscribe();
  }
  if (blocked) {
    server.SendOutgoing(sub, 100);
    CHECK(subscriber.writeTextCalls.empty());
    CHECK(subscriber.writeBinaryCalls.empty());
    subscriber.defaultReady = true;
  }
  for (int t = 200; t <= 800; t += 200) {
    server.SendOutgoing(pub, t);
    server.SendOutgoing(sub, t);
  }
  REQUIRE(subscriber.disconnectCalls.empty());
  REQUIRE(publisher.writeTextCalls.size() == 3);
  REQUIRE(subscriber.writeTextCalls.size() == 3);
  REQUIRE(subscriber.writeBinaryCalls.size() == 3);
  for (size_t i = 0; i < 3; ++i) {
    auto [topic, value] = DecodeServerBinary1(subscriber.writeBinaryCalls[i]);
    CHECK(value.GetRaw().front() == i + 1);
  }
  CHECK(subscriber.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest HeartbeatDuringDeferredEvents",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  enum class Scenario { FAST, NORMAL, LOOPBACK };
  auto scenario =
      GENERATE(Scenario::FAST, Scenario::NORMAL, Scenario::LOOPBACK);
  bool loopback = scenario == Scenario::LOOPBACK;
  constexpr int COUNT = 12;
  constexpr size_t EVENT_SIZE = 170'000;
  for (int uid = 1; uid <= COUNT; ++uid) {
    queue.msgs.emplace_back(net::ClientMessage{
        net::PublishMsg{uid,
                        "data/" + std::to_string(uid),
                        "raw",
                        wpi::util::json::object("cached", false),
                        {}}});
    REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }
  net::MockWireConnection wire;
  wire.version = 0x0401;
  wire.defaultLastReceivedTime = 1000;
  SetPeriodicRecorder clock;
  auto id =
      server.AddClient("sub", "", loopback, wire, clock.AsStdFunction()).second;
  server.SendOutgoing(id, 1000);
  uint32_t periodMs = scenario == Scenario::FAST ? 100 : 200;
  bool stall = GENERATE(false, true);
  CAPTURE(periodMs, loopback, stall);
  // Immediate loopback writes stay charged until their callbacks run.
  size_t inFlight = 0;
  auto startWrite = [&](size_t bytes) {
    REQUIRE(wire.ReserveOutgoing(bytes));
    inFlight += bytes;
  };
  if (loopback) {
    wire.onSendBinary = [&] { startWrite(EVENT_SIZE + 5'000); };
  }
  // Fill the snapshot budget without serializing large JSON properties
  // for each event. Keep enough queued data to pause reads across pings.
  constexpr size_t BUSY = net::WireConnection::MAX_OUTGOING_BYTES / 2;
  REQUIRE(wire.ReserveOutgoing(BUSY));
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.periodic = periodMs / 1000.0, .prefixMatch = true});
  for (int uid = 1; uid <= COUNT; ++uid) {
    SetLocalRawValue(*this, uid, EVENT_SIZE, uid);
  }
  wire.ReleaseOutgoing(BUSY);
  CHECK(wire.GetOutgoingSize() >= COUNT * EVENT_SIZE);
  CHECK(wire.writeTextCalls.empty());
  CHECK(wire.sendTextCalls.empty());
  REQUIRE(wire.disconnectCalls.empty());
  ProcessPublish(server, id, 1, "new");
  REQUIRE(clock.calls.back() == periodMs);
  REQUIRE(wire.stopReadCalls == 1);
  for (uint32_t t = 1000 + periodMs; t <= 3800; t += periodMs) {
    // Stop making progress after 400 ms. A paused reader must still
    // time out one second after the last successful write.
    if (stall && t > 1400) {
      wire.defaultReady = false;
    } else if (inFlight) {
      wire.ReleaseOutgoing(inFlight);
      inFlight = 0;
    }
    // The wire can only receive pongs while the server is reading.
    if (wire.startReadCalls >= wire.stopReadCalls) {
      wire.defaultLastReceivedTime = t;
    }
    if (server.SendOutgoing(id, t)) {
      if (server.ProcessIncomingMessages(16)) {
        REQUIRE_FALSE(server.ProcessIncomingMessages(16));
      }
    }
    CAPTURE(t, wire.startReadCalls, wire.writeBinaryCalls.size(),
            wire.sendBinaryCalls.size());
    if (t == 1400) {
      CHECK(wire.startReadCalls == 0);
      CHECK(wire.writeBinaryCalls.size() + wire.sendBinaryCalls.size() > 0);
    }
    if (stall && t == 2600) {
      REQUIRE(wire.disconnectCalls.size() == 1);
      CHECK(wire.disconnectCalls.front() == "connection timed out");
      CHECK(wire.startReadCalls == 0);
      return;
    }
    REQUIRE(wire.disconnectCalls.empty());
  }
  CHECK(wire.startReadCalls == 1);
  CHECK(wire.writeBinaryCalls.size() + wire.sendBinaryCalls.size() == COUNT);
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest PublishWhileStreaming",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});
  SetLocalRawValue(*this, 2, 1'200'000, 2);
  ProcessPublish(server, id, 7, "another", "raw");
  REQUIRE(wire.stopReadCalls == 1);
  // A live update arrives before every send. Only the end of a send has
  // an empty queue in which to resume the deferred event.
  for (int i = 1; i <= 40; ++i) {
    SetLocalRawValue(*this, 1, 8, static_cast<uint8_t>(i));
    if (server.SendOutgoing(id, 100 * i)) {
      if (server.ProcessIncomingMessages(16)) {
        REQUIRE_FALSE(server.ProcessIncomingMessages(16));
      }
    }
    if (wire.startReadCalls) {
      wire.defaultLastReceivedTime = 100 * i;
    }
  }
  CAPTURE(wire.GetOutgoingSize(), wire.writeBinaryCalls.size());
  CHECK(wire.disconnectCalls.empty());
  CHECK(wire.startReadCalls == 1);
  CHECK(wire.writeBinaryCalls.size() == 41);
  REQUIRE(wire.writeTextCalls.size() == 3);
  CHECK(wire.writeTextCalls.back().contains("\"pubuid\":7"));
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest SnapshotWhileStreaming",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  constexpr size_t STREAM_SIZE = 1'200'000;
  PublishLocalRaw(*this, 1, STREAM_SIZE);
  PublishLocalRaw(*this, 2, 10);
  net::MockWireConnection wire;
  wire.version = 0x0400;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"}, {.prefixMatch = true});

  // Each update fills a batch before the next send, but the wire always drains.
  for (int i = 1; i <= 12; ++i) {
    if (i > 1) {
      SetLocalRawValue(*this, 1, STREAM_SIZE, static_cast<uint8_t>(i));
    }
    server.SendOutgoing(id, i * 100);
  }
  CHECK(wire.disconnectCalls.empty());
  CHECK(wire.writeTextCalls.size() == 2);
  int snapshots = 0;
  int updates = 0;
  for (auto& data : wire.writeBinaryCalls) {
    auto [topic, value] = DecodeServerBinary1(data);
    auto raw = value.GetRaw();
    if (raw.size() == STREAM_SIZE) {
      ++updates;
      CHECK(raw.front() == updates);
    } else {
      ++snapshots;
      REQUIRE(raw.size() == 10);
      CHECK(raw.front() == 2);
    }
  }
  CHECK(updates == 12);
  CHECK(snapshots == 1);
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DeferredSendAllUpdates",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection wire;
  wire.version = 0x0400;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  constexpr size_t BATCH_SIZE = 1'200'000;
  SECTION("The previous batch drains on a periodic send") {
    PublishLocalRaw(*this, 2, BATCH_SIZE);
    PublishLocalRaw(*this, 1, 10);
    ProcessSubscribe(server, id, 1, {"data/"},
                     {.sendAll = true, .prefixMatch = true});
    server.SendOutgoing(id, 100);
  }
  SECTION("An immediate write completes between periodic sends") {
    PublishLocalRaw(*this, 1, 10);
    REQUIRE(wire.ReserveOutgoing(BATCH_SIZE));
    ProcessSubscribe(server, id, 1, {"data/1"}, {.sendAll = true});
    wire.ReleaseOutgoing(BATCH_SIZE);
  }
  SECTION("The first value arrives before the deferred announcement") {
    queue.msgs.emplace_back(net::ClientMessage{
        net::PublishMsg{1, "data/1", "raw", wpi::util::json::object(), {}}});
    REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
    REQUIRE(wire.ReserveOutgoing(BATCH_SIZE));
    ProcessSubscribe(server, id, 1, {"data/1"}, {.sendAll = true});
    wire.ReleaseOutgoing(BATCH_SIZE);
    SetLocalRawValue(*this, 1, 10, 1);
  }

  // Both changes arrive before the next opportunity to resume the snapshot.
  SetLocalRawValue(*this, 1, 10, 2);
  SetLocalRawValue(*this, 1, 10, 3);
  server.SendOutgoing(id, 200);
  server.SendOutgoing(id, 300);
  CHECK(wire.disconnectCalls.empty());
  REQUIRE_FALSE(wire.writeTextCalls.empty());
  std::vector<int> updates;
  for (auto& data : wire.writeBinaryCalls) {
    auto [topic, value] = DecodeServerBinary1(data);
    if (value.GetRaw().size() == 10) {
      CHECK(wire.writeTextCalls.back() ==
            EncodeText1(net::ServerMessage{
                net::AnnounceMsg{"data/1", topic, "raw", std::nullopt,
                                 wpi::util::json::object()}}));
      updates.emplace_back(value.GetRaw().front());
    }
  }
  CHECK(updates == std::vector<int>{1, 2, 3});
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest PendingSnapshotWithCoPublisher",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishLocalRaw(*this, 1, 1'200'000);
  net::MockWireConnection publisher, subscriber;
  publisher.version = subscriber.version = 0x0400;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  ProcessPublish(server, pubId, 1, "data/small");
  ProcessPublish(server, subId, 7, "data/small");
  server.SendOutgoing(subId, 100);
  bool sendAll = GENERATE(false, true);
  bool hasInitialValue = GENERATE(false, true);
  CAPTURE(sendAll, hasInitialValue);
  if (hasInitialValue) {
    ProcessValue(server, pubId, 1, Value::MakeDouble(1.0, 10'000));
    ProcessSubscribe(server, subId, 1, {"data/"},
                     {.sendAll = sendAll, .prefixMatch = true});
  } else {
    // Defer the second subscription before the topic has any value.
    ProcessSubscribe(server, subId, 1, {"data/1"}, {});
    ProcessSubscribe(server, subId, 2, {"data/small"}, {.sendAll = sendAll});
  }
  ProcessValue(server, subId, 7, Value::MakeDouble(2.0, 20'000));
  server.SendOutgoing(subId, 200);
  server.SendOutgoing(subId, 300);
  CHECK(subscriber.disconnectCalls.empty());
  size_t expected = hasInitialValue ? 2 : 1;
  REQUIRE(subscriber.writeBinaryCalls.size() == expected);
  if (hasInitialValue) {
    auto [id, value] = DecodeServerBinary1(subscriber.writeBinaryCalls[1]);
    REQUIRE(value.IsDouble());
    CHECK(value.GetDouble() == 1.0);
  }
  ProcessValue(server, pubId, 1, Value::MakeDouble(3.0, 30'000));
  server.SendOutgoing(subId, 400);
  REQUIRE(subscriber.writeBinaryCalls.size() == expected + 1);
  CHECK(DecodeServerBinary1(subscriber.writeBinaryCalls.back())
            .second.GetDouble() == 3.0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ResumesCurrentSnapshot",
                 "[ntcore][server]") {
  net::MockWireConnection publisher;
  net::MockWireConnection subscriber;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  for (int i = 1; i <= 3; ++i) {
    ProcessPublish(server, pubId, i, std::to_string(i));
    ProcessValue(server, pubId, i, Value::MakeDouble(i, 10'000));
  }
  // Hold the connection busy while the snapshot changes.
  auto busy = net::WireConnection::MAX_OUTGOING_BYTES - 100;
  REQUIRE(subscriber.ReserveOutgoing(busy));
  ProcessSubscribe(server, subId, 1, {"1", "2"}, {});
  ProcessSubscribe(server, subId, 2, {"3"}, {});
  REQUIRE(subscriber.disconnectCalls.empty());
  ProcessValue(server, pubId, 1, Value::MakeDouble(4, 20'000));
  ProcessUnpublish(server, pubId, 2);
  ProcessUnsubscribe(server, subId, 2);
  subscriber.ReleaseOutgoing(busy);
  server.SendOutgoing(subId, 100);
  server.SendOutgoing(subId, 200);
  REQUIRE(subscriber.disconnectCalls.empty());
  REQUIRE(subscriber.writeTextCalls.size() == 1);
  REQUIRE(subscriber.writeBinaryCalls.size() == 1);
  auto [id, value] = DecodeServerBinary1(subscriber.writeBinaryCalls[0]);
  CHECK(value.GetDouble() == 4);
  CHECK(subscriber.writeTextCalls[0] ==
        EncodeText1(net::ServerMessage{net::AnnounceMsg{
            "1", id, "double", std::nullopt, wpi::util::json::object()}}));
  CHECK(subscriber.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest DeferredUncachedUpdate",
                 "[ntcore][server]") {
  net::MockWireConnection publisher;
  net::MockWireConnection subscriber;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;
  server.ProcessIncomingText(
      pubId, EncodeText(std::vector{net::ClientMessage{
                 net::PublishMsg{1,
                                 "events",
                                 "double",
                                 wpi::util::json::object("cached", false),
                                 {}}}}));
  auto busy = net::WireConnection::MAX_OUTGOING_BYTES / 2;
  REQUIRE(subscriber.ReserveOutgoing(busy));
  ProcessSubscribe(server, subId, 1, {"events"}, {});
  ProcessValue(server, pubId, 1, Value::MakeDouble(1, 10'000));
  subscriber.ReleaseOutgoing(busy);
  server.SendOutgoing(subId, 100);
  server.SendOutgoing(subId, 200);
  REQUIRE(subscriber.disconnectCalls.empty());
  using Wire = net::MockWireConnection;
  CheckCallOrder<Wire::GetLastReceivedTimeCall, Wire::SendPingCall,
                 Wire::ReadyCall, Wire::WriteTextCall, Wire::WriteBinaryCall,
                 Wire::FlushCall>(subscriber.calls);
  CHECK(DecodeServerBinary1(subscriber.writeBinaryCalls.front())
            .second.GetDouble() == 1);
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

TEST_CASE_METHOD(ServerImplTest, "ServerImplTest ReuseOfDeferredId",
                 "[ntcore][server]") {
  net::MockWireConnection publisher;
  net::MockWireConnection subscriber;
  subscriber.version = 0x0400;
  auto pubId =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  auto subId =
      server.AddClient("sub", "", false, subscriber, [](uint32_t) {}).second;

  // Set the next deadline for the slow queue to 10 seconds.
  ProcessPublish(server, pubId, 1, "slow");
  ProcessPublish(server, pubId, 2, "old");
  ProcessSubscribe(server, subId, 1, {"slow"}, {.periodic = 10.0});
  server.SendAllOutgoing(100, false);
  REQUIRE(subscriber.writeTextCalls.size() == 1);
  REQUIRE(publisher.writeTextCalls.size() == 2);
  net::WireDecodeText("[" + publisher.writeTextCalls.back() + "]", local,
                      logger);
  REQUIRE(local.announceCalls.size() == 1);
  auto oldId = local.announceCalls.front().id;

  constexpr size_t BUSY = 1'200'000;
  REQUIRE(subscriber.ReserveOutgoing(BUSY));
  ProcessSubscribe(server, subId, 2, {"old"}, {.periodic = 10.0});
  subscriber.ReleaseOutgoing(BUSY);

  SECTION("A resumed announcement uses its subscription period") {
    server.SendOutgoing(subId, 200);
    CHECK(subscriber.writeTextCalls.size() == 1);
    server.SendOutgoing(subId, 10'000);
    REQUIRE(subscriber.writeTextCalls.size() == 2);
    CHECK(subscriber.writeTextCalls.back().contains("\"old\""));
  }

  SECTION("A new publisher does not inherit the deleted topic's period") {
    ProcessUnpublish(server, pubId, 2);
    // Each deletion frees three IDs. Fill the freelist to reuse the old ID.
    for (int i = 0; i < 5; ++i) {
      ProcessPublish(server, pubId, 2, "filler");
      ProcessUnpublish(server, pubId, 2);
    }
    ProcessPublish(server, subId, 3, "new");
    server.SendOutgoing(subId, 200);
    REQUIRE(subscriber.writeTextCalls.size() == 2);
    CHECK(subscriber.writeTextCalls.back() ==
          EncodeText1(net::ServerMessage{net::AnnounceMsg{
              "new", oldId, "double", 3, wpi::util::json::object()}}));
    server.SendOutgoing(subId, 10'000);
    CHECK(subscriber.writeTextCalls.size() == 2);
  }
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

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest LoopbackPendingValueDuringReplay",
                 "[ntcore][server][websocket]") {
  namespace uv = wpi::net::uv;
  server.SetLocal(&local, &queue);
  constexpr size_t SIZE = 2'097'000;
  net::MockWireConnection publisher;
  auto pubId =
      server.AddClient("publisher", "", false, publisher, [](uint32_t) {})
          .second;
  ProcessPublish(server, pubId, 1, "data/1", "raw");
  ProcessPublish(server, pubId, 2, "data/2", "raw");
  ProcessValue(server, pubId, 1,
               Value::MakeRaw(std::vector<uint8_t>(SIZE, 1), 10'000));
  ProcessValue(server, pubId, 2,
               Value::MakeRaw(std::vector<uint8_t>(SIZE, 2), 10'000));
  auto loop = uv::Loop::Create();
  auto listener = uv::Tcp::Create(loop);
  auto client = uv::Tcp::Create(loop);
  std::shared_ptr<net::WebSocketConnection> wire;
  auto timer = uv::Timer::Create(loop);
  bool ready = false;
  enum class Action {
    REMOVE,
    CLEAR_CACHE,
    OLDER_PUBLISHER,
    BUSY_OLDER_PUBLISHER
  };
  auto action = GENERATE(Action::REMOVE, Action::CLEAR_CACHE,
                         Action::OLDER_PUBLISHER, Action::BUSY_OLDER_PUBLISHER);
  CAPTURE(static_cast<int>(action));
  bool older = action == Action::OLDER_PUBLISHER ||
               action == Action::BUSY_OLDER_PUBLISHER;
  bool busyOlder = action == Action::BUSY_OLDER_PUBLISHER;
  net::MockWireConnection publisher2;
  auto pubId2 =
      server.AddClient("second", "", false, publisher2, [](uint32_t) {}).second;
  if (older) {
    ProcessPublish(server, pubId2, 2, "data/2", "raw");
  }
  std::vector<int> received;
  bool pingReceived = false;
  listener->Bind("127.0.0.1", 0);
  listener->Listen([&] {
    auto http = wpi::net::WebSocketServer::Create(*listener->Accept());
    http->connected.connect([&](std::string_view, auto& ws) {
      wire = std::make_shared<net::WebSocketConnection>(ws, 0x0401, logger);
      auto id =
          server.AddClient("sub", "", true, *wire, [](uint32_t) {}).second;
      // Keep replay pending independently of the platform's socket buffers.
      constexpr size_t BUSY = 64 * 1024;
      REQUIRE(wire->ReserveOutgoing(BUSY));
      ProcessSubscribe(server, id, 1, {"data/"},
                       {.sendAll = true, .prefixMatch = true});
      wire->ReleaseOutgoing(BUSY);
      ready = wire->Ready();
      if (older) {
        // A newer cached snapshot must not stand in for an older event.
        constexpr size_t BACKLOG = 1'100'000;
        if (busyOlder) {
          REQUIRE(wire->ReserveOutgoing(BACKLOG));
        }
        ProcessValue(server, pubId2, 2,
                     Value::MakeRaw(
                         std::vector<uint8_t>(busyOlder ? 8 : SIZE, 3), 5'000));
        if (busyOlder) {
          wire->ReleaseOutgoing(BACKLOG);
        }
      } else {
        ProcessValue(server, pubId, 2,
                     Value::MakeRaw(std::vector<uint8_t>(SIZE, 3), 20'000));
        if (action == Action::REMOVE) {
          ProcessUnpublish(server, pubId, 2);
        } else {
          server.ProcessIncomingText(
              pubId,
              EncodeText(std::vector{net::ClientMessage{net::SetPropertiesMsg{
                  "data/2", wpi::util::json::object("cached", false)}}}));
        }
      }
      timer->timeout.connect(
          [&, id] { server.SendOutgoing(id, loop->Now().count()); });
      timer->Start(uv::Timer::Time{0}, uv::Timer::Time{100});
    });
  });
  std::string ip;
  unsigned int port = 0;
  REQUIRE(uv::AddrToName(listener->GetSock(), &ip, &port) == 0);
  client->Connect(ip, port, [&] {
    auto ws = wpi::net::WebSocket::CreateClient(*client, "/test", ip);
    ws->SetMaxMessageSize(2 * 1024 * 1024);
    ws->binary.connect([&](auto data, bool) {
      while (!data.empty()) {
        int topic;
        Value value;
        std::string error;
        REQUIRE(net::WireDecodeBinary(&data, &topic, &value, &error, 0));
        REQUIRE(value.GetRaw().size() ==
                (busyOlder && value.GetRaw().front() == 3 ? 8 : SIZE));
        received.push_back(value.GetRaw().front());
      }
      if (received.size() == 3 && pingReceived) {
        loop->Stop();
      }
    });
    ws->ping.connect([&](auto) {
      pingReceived = true;
      if (received.size() == 3) {
        loop->Stop();
      }
    });
    ws->closed.connect([&](uint16_t, std::string_view) { loop->Stop(); });
  });
  uv::Timer::SingleShot(loop, uv::Timer::Time{5000}, [&] { loop->Stop(); });
  loop->Run();
  loop->Walk([](auto& handle) { handle.Close(); });
  loop->Run();
  REQUIRE(wire);
  CAPTURE(ready, received, wire->GetDisconnectReason());
  CHECK(wire->GetDisconnectReason().empty());
  REQUIRE(received.size() == 3);
  CHECK(std::count(received.begin(), received.end(), 1) == 1);
  CHECK(std::count(received.begin(), received.end(), 3) == 1);
  CHECK(std::find(received.begin(), received.end(), 2) <
        std::find(received.begin(), received.end(), 3));
  CHECK(pingReceived);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest CachedLiveUpdateBeforeUnannounce",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
      1,
      "data/1",
      "raw",
      wpi::util::json::object("description", std::string(1'100'000, 'x')),
      {}}});
  queue.msgs.emplace_back(net::ClientMessage{
      net::PublishMsg{2, "data/2", "raw", wpi::util::json::object(), {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  bool all = GENERATE(false, true);
  CAPTURE(all);
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = all, .prefixMatch = true});
  wire.onWriteBinary = [&](auto) {
    CHECK(wire.writeTextCalls.size() == 2);
    return 0;
  };
  SetLocalRawValue(*this, 2, 8, 2);
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  CHECK(wire.disconnectCalls.empty());
  CHECK(wire.writeTextCalls.size() == 3);
  REQUIRE(wire.writeBinaryCalls.size() == 1);
  CHECK(DecodeServerBinary1(wire.writeBinaryCalls.front())
            .second.GetRaw()
            .front() == 2);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest OlderCoPublisherBeforeDeferredAnnouncement",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  PublishEventTopic(*this, 2);
  queue.msgs.emplace_back(net::ClientMessage{net::SetPropertiesMsg{
      "data/2", wpi::util::json::object("cached", true)}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  SetLocalRawValue(*this, 2, 8, 2);
  net::MockWireConnection subscriber, publisher;
  auto sub =
      server.AddClient("sub", "", true, subscriber, [](uint32_t) {}).second;
  auto pub =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  ProcessPublish(server, pub, 2, "data/2", "raw");
  constexpr size_t BUSY = 1'100'000;
  REQUIRE(subscriber.ReserveOutgoing(BUSY));
  ProcessSubscribe(server, sub, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  ProcessValue(server, pub, 2,
               Value::MakeRaw(std::vector<uint8_t>(8, 3), 5'000));
  subscriber.ReleaseOutgoing(BUSY);
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(sub, t);
  }
  CHECK(subscriber.disconnectCalls.empty());
  REQUIRE(subscriber.writeBinaryCalls.size() == 2);
  auto [topic, snapshot] = DecodeServerBinary1(subscriber.writeBinaryCalls[0]);
  auto [liveTopic, event] = DecodeServerBinary1(subscriber.writeBinaryCalls[1]);
  CHECK(topic == liveTopic);
  CHECK(snapshot.time() == 20'000);
  CHECK(snapshot.GetRaw().front() == 2);
  CHECK(event.time() == 5'000);
  CHECK(event.GetRaw().front() == 3);
  CHECK(subscriber.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest DeferredEventLeavesRoomForUnannounce",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishEventTopic(*this, 1);
  auto props =
      wpi::util::json::object("description", std::string(2'086'000, 'x'));
  props["cached"] = false;
  queue.msgs.emplace_back(net::ClientMessage{net::PublishMsg{
      2, "data/" + std::string(10'000, 't'), "raw", std::move(props), {}}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", false, wire, [](uint32_t) {}).second;
  ProcessSubscribe(server, id, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  wire.onWriteBinary = [&](auto) {
    CHECK(wire.writeTextCalls.size() == 2);
    return 0;
  };
  SetLocalRawValue(*this, 2, 2'096'800, 2);
  REQUIRE(wire.disconnectCalls.empty());
  queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
  REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  CAPTURE(wire.disconnectCalls);
  CHECK(wire.disconnectCalls.empty());
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  CHECK(wire.writeTextCalls.size() == 3);
  REQUIRE(wire.writeBinaryCalls.size() == 1);
  CHECK(DecodeServerBinary1(wire.writeBinaryCalls.front())
            .second.GetRaw()
            .front() == 2);
  CHECK(wire.GetOutgoingSize() == 0);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest CachePropertiesPreserveValueOrder",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  PublishLocalRaw(*this, 1, 8);
  net::MockWireConnection wire;
  bool cached = true;
  int cachedValue = 0;
  std::vector<std::string> events;
  wire.onWriteText = [&](auto text) {
    net::MockServerMessageHandler receiver;
    net::WireDecodeText("[" + std::string{text} + "]", receiver, logger);
    for (auto& announce : receiver.announceCalls) {
      if (auto flag = announce.properties.lookup("cached")) {
        cached = flag->get_bool();
      }
    }
    for (auto& property : receiver.propertiesUpdateCalls) {
      if (auto flag = property.update.lookup("cached")) {
        cached = flag->get_bool();
        events.emplace_back(cached ? "enable" : "disable");
      }
    }
    if (!cached) {
      cachedValue = 0;
    }
    return 0;
  };
  auto accept = [&](std::span<const uint8_t> bytes) {
    auto [id, value] = DecodeServerBinary1(bytes);
    int n = value.GetRaw().front();
    events.emplace_back("value" + std::to_string(n));
    if (cached) {
      cachedValue = n;
    }
  };
  wire.onWriteBinary = [&](auto bytes) {
    accept(bytes);
    return 0;
  };
  wire.onSendBinary = [&] { accept(wire.sendBinaryCalls.back()); };
  auto id = server.AddClient("sub", "", true, wire, [](uint32_t) {}).second;
  constexpr size_t BUSY = 1'100'000;
  REQUIRE(wire.ReserveOutgoing(BUSY));
  ProcessSubscribe(server, id, 1, {"data/1"}, {});
  wire.ReleaseOutgoing(BUSY);
  auto setCached = [&](bool enable) {
    queue.msgs.emplace_back(net::ClientMessage{net::SetPropertiesMsg{
        "data/1", wpi::util::json::object("cached", enable)}});
    REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  };
  setCached(false);
  SetLocalRawValue(*this, 1, 8, 2);
  setCached(true);
  SetLocalRawValue(*this, 1, 8, 3);
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(id, t);
  }
  CAPTURE(events, cached, cachedValue);
  REQUIRE(wire.disconnectCalls.empty());
  CHECK(cachedValue == 3);
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest LoopbackReplayIgnoresPeriodicDeadline",
                 "[ntcore][server]") {
  server.SetLocal(&local, &queue);
  net::MockWireConnection wire;
  auto id = server.AddClient("sub", "", true, wire, [](uint32_t) {}).second;
  auto setCached = [&](int topic, bool enable) {
    queue.msgs.emplace_back(net::ClientMessage{
        net::SetPropertiesMsg{"data/" + std::to_string(topic),
                              wpi::util::json::object("cached", enable)}});
    REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  };
  constexpr size_t BUSY = 1'100'000;
  for (int topic : {1, 2}) {
    PublishLocalRaw(*this, topic, 8);
    REQUIRE(wire.ReserveOutgoing(BUSY));
    ProcessSubscribe(server, id, topic, {"data/" + std::to_string(topic)},
                     {.periodic = 5.0, .sendAll = true});
    wire.ReleaseOutgoing(BUSY);
    setCached(topic, false);
    server.SendOutgoing(id, 100 * topic);
    CAPTURE(topic, wire.GetOutgoingSize());
    CHECK(wire.writeBinaryCalls.size() + wire.sendBinaryCalls.size() ==
          static_cast<size_t>(topic));
  }
  CHECK(wire.disconnectCalls.empty());
}

TEST_CASE_METHOD(ServerImplTest,
                 "ServerImplTest LoopbackReplayWithControlFramesInFlight",
                 "[ntcore][server]") {
  struct Wire : net::MockWireConnection {
    void SendText(wpi::util::function_ref<void(wpi::util::raw_ostream&)> writer)
        override {
      net::MockWireConnection::SendText(writer);
      // Windows keeps these buffers until asynchronous writes complete.
      constexpr size_t CHARGE = 8192;
      REQUIRE(ReserveOutgoing(CHARGE));
      inFlight += CHARGE;
    }
    size_t inFlight = 0;
  } wire;
  server.SetLocal(&local, &queue);
  constexpr size_t SIZE = 2'097'000;
  PublishLocalRaw(*this, 1, SIZE);
  PublishLocalRaw(*this, 2, SIZE);
  net::MockWireConnection publisher;
  auto pub =
      server.AddClient("pub", "", false, publisher, [](uint32_t) {}).second;
  ProcessPublish(server, pub, 2, "data/2", "raw");
  auto sub = server.AddClient("sub", "", true, wire, [](uint32_t) {}).second;
  enum class Action { REMOVE, CLEAR_CACHE, OLDER_PUBLISHER };
  auto action =
      GENERATE(Action::REMOVE, Action::CLEAR_CACHE, Action::OLDER_PUBLISHER);
  CAPTURE(static_cast<int>(action));
  wire.defaultReady = false;
  constexpr size_t BUSY = 64 * 1024;
  REQUIRE(wire.ReserveOutgoing(BUSY));
  ProcessSubscribe(server, sub, 1, {"data/"},
                   {.sendAll = true, .prefixMatch = true});
  wire.ReleaseOutgoing(BUSY);
  if (action == Action::OLDER_PUBLISHER) {
    ProcessValue(server, pub, 2,
                 Value::MakeRaw(std::vector<uint8_t>(SIZE, 3), 5'000));
  } else {
    SetLocalRawValue(*this, 2, SIZE, 3);
    if (action == Action::REMOVE) {
      // Only the local publisher should keep this topic alive.
      ProcessUnpublish(server, pub, 2);
      queue.msgs.emplace_back(net::ClientMessage{net::UnpublishMsg{2}});
    } else {
      queue.msgs.emplace_back(net::ClientMessage{net::SetPropertiesMsg{
          "data/2", wpi::util::json::object("cached", false)}});
    }
    REQUIRE_FALSE(server.ProcessLocalMessages(UINT_MAX));
  }
  CAPTURE(wire.inFlight, wire.GetOutgoingSize(), wire.disconnectCalls);
  REQUIRE(wire.disconnectCalls.empty());
  wire.ReleaseOutgoing(wire.inFlight);
  wire.inFlight = 0;
  wire.defaultReady = true;
  for (int t = 100; t <= 600; t += 100) {
    server.SendOutgoing(sub, t);
  }
  REQUIRE(wire.disconnectCalls.empty());
  REQUIRE(wire.writeBinaryCalls.size() == 3);
  std::vector<int> values;
  for (auto& bytes : wire.writeBinaryCalls) {
    values.push_back(DecodeServerBinary1(bytes).second.GetRaw().front());
  }
  CHECK(std::count(values.begin(), values.end(), 1) == 1);
  CHECK(std::count(values.begin(), values.end(), 2) == 1);
  CHECK(std::count(values.begin(), values.end(), 3) == 1);
  CHECK(std::find(values.begin(), values.end(), 2) <
        std::find(values.begin(), values.end(), 3));
  CHECK(wire.GetOutgoingSize() == 0);
}

}  // namespace wpi::nt
