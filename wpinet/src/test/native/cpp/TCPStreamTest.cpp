// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/TCPStream.h"

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "wpi/net/TCPConnector.h"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Tcp.hpp"
#include "wpi/net/uv/util.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/scope"

namespace wpi::net {

TEST_CASE("Nonblocking TCP receive reports would-block on an idle connection",
          "[tcp]") {
  auto loop = uv::Loop::Create();
  REQUIRE(loop);
  auto server = uv::Tcp::Create(loop);
  REQUIRE(server);
  auto cleanup = wpi::util::scope_exit{[&] {
    server->Close();
    loop->Run();
  }};
  server->Bind("127.0.0.1", 0);
  server->Listen();
  std::string ip;
  unsigned int port = 0;
  REQUIRE(uv::AddrToName(server->GetSock(), &ip, &port) == 0);

  wpi::util::Logger logger;
  auto stream = TCPConnector::connect(ip.c_str(), port, logger, 1);
  REQUIRE(stream);
  REQUIRE(stream->setBlocking(false));
  char byte;
  NetworkStream::Error err = NetworkStream::Error::CONNECTION_CLOSED;
  CHECK(stream->receive(&byte, 1, &err) == 0);
  CHECK(err == NetworkStream::Error::WOULD_BLOCK);
}

}  // namespace wpi::net
