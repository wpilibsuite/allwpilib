// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "net/WebSocketConnection.hpp"

#include <memory>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/net/WebSocket.hpp"
#include "wpi/net/WebSocketServer.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Tcp.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/net/uv/util.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/raw_ostream.hpp"

namespace wpi::nt::net {
namespace uv = wpi::net::uv;

TEST_CASE("WebSocketConnection charges serializer buffers for immediate sends",
          "[ntcore][websocket]") {
  enum class Send { SERVER_BINARY, SERVER_PING, CLIENT_BINARY, CLIENT_MAX };
  auto kind = GENERATE(Send::SERVER_BINARY, Send::SERVER_PING,
                       Send::CLIENT_BINARY, Send::CLIENT_MAX);
  bool fromClient = kind == Send::CLIENT_BINARY || kind == Send::CLIENT_MAX;
  CAPTURE(kind);
  auto loop = uv::Loop::Create();
  auto listener = uv::Tcp::Create(loop);
  auto client = uv::Tcp::Create(loop);
  wpi::util::Logger logger;
  std::shared_ptr<WebSocketConnection> wire;
  bool received = false;
  auto run = [&](wpi::net::WebSocket& ws) {
    wire = std::make_shared<WebSocketConnection>(ws, 0x0401, logger);
    if (kind == Send::CLIENT_MAX) {
      wire->SendBinary(
          [](auto& os) { os << std::string(2 * 1024 * 1024, 'x'); });
      return;
    }
    // Leave room for the caller's buffers, but not the serializer's header
    // block (server) or the masked copy (client).
    auto remaining = kind == Send::CLIENT_BINARY ? 6000u : 2048u;
    auto busy = WireConnection::MAX_OUTGOING_BYTES - remaining;
    CHECK(wire->ReserveOutgoing(busy));
    if (kind == Send::SERVER_PING) {
      wire->SendPing(100);
    } else {
      wire->SendBinary([&](auto& os) {
        os << std::string(kind == Send::CLIENT_BINARY ? 4096 : 8, 'x');
      });
    }
    CHECK(wire->OutgoingOverflow());
    CHECK(wire->GetOutgoingSize() == busy);
    wire->ReleaseOutgoing(busy);
    loop->Stop();
  };

  listener->Bind("127.0.0.1", 0);
  listener->Listen([&] {
    auto server = wpi::net::WebSocketServer::Create(*listener->Accept());
    server->connected.connect([&](std::string_view, auto& ws) {
      if (!fromClient) {
        run(ws);
      } else {
        ws.SetMaxMessageSize(2 * 1024 * 1024);
        ws.binary.connect([&](auto data, bool) {
          received = data.size() == 2 * 1024 * 1024;
          loop->Stop();
        });
      }
    });
  });
  std::string ip;
  unsigned int port = 0;
  REQUIRE(uv::AddrToName(listener->GetSock(), &ip, &port) == 0);
  client->Connect(ip, port, [&] {
    auto ws = wpi::net::WebSocket::CreateClient(*client, "/test", ip);
    ws->open.connect([&, s = ws.get()](std::string_view) {
      if (fromClient) {
        run(*s);
      }
    });
  });
  uv::Timer::SingleShot(loop, uv::Timer::Time{5000}, [&] { loop->Stop(); });
  loop->Run();
  loop->Walk([](auto& handle) { handle.Close(); });
  loop->Run();
  REQUIRE(wire);
  if (kind == Send::CLIENT_MAX) {
    CHECK_FALSE(wire->OutgoingOverflow());
    CHECK(received);
  }
  CHECK(wire->GetOutgoingSize() == 0);
}

}  // namespace wpi::nt::net
