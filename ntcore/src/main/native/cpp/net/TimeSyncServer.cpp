// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "TimeSyncServer.hpp"

#include <array>

#include "net/TimeSyncStructs.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/struct/Struct.hpp"

using namespace wpi::net;

void wpi::tsp::TimeSyncServer::UdpCallback(uv::Buffer& data, size_t n,
                                           const sockaddr& sender,
                                           unsigned flags) {
  uint64_t received = nt::Now();
  if (n != wpi::util::Struct<TspPing>::GetSize() ||
      (flags & UV_UDP_PARTIAL) != 0) {
    WPI_WARNING(m_logger, "Invalid TSP ping size: {}", n);
    return;
  }
  TspPing ping{wpi::util::UnpackStruct<TspPing>(data.bytes().first(n))};

  if (ping.version != TSP_VERSION) {
    WPI_WARNING(m_logger, "Invalid TSP ping version: {}", ping.version);
    return;
  }
  if (ping.message_id != 1) {
    WPI_WARNING(m_logger, "Invalid TSP ping message ID: {}", ping.message_id);
    return;
  }

  ping.message_id = 2;
  std::array<uint8_t, wpi::util::Struct<TspPong>::GetSize()> pongData;
  wpi::util::PackStruct(
      pongData, TspPong{ping, received, static_cast<uint64_t>(nt::Now())});
  uv::Buffer pongBuf{pongData};
  int sent = m_udp->TrySend(sender, {&pongBuf, 1});
  if (static_cast<size_t>(sent) != pongData.size()) {
    WPI_WARNING(m_logger, "Could not send TSP pong");
  }
}

wpi::tsp::TimeSyncServer::TimeSyncServer(wpi::util::Logger& logger,
                                         std::string_view listenAddress,
                                         unsigned int port)
    : m_logger{logger} {
  m_loopRunner.ExecSync([this, listenAddress, port](uv::Loop& loop) {
    m_udp = uv::Udp::Create(loop, AF_INET);
    if (!m_udp) {
      return;
    }
    // Bind reports errors synchronously. Starting receive after a failed
    // bind would silently select an ephemeral port.
    bool failed = false;
    auto onError = m_udp->error.connect_scoped([&](uv::Error err) {
      failed = true;
      WPI_WARNING(m_logger, "TSP socket error: {}", err.str());
    });
    m_udp->Bind(listenAddress, port);
    if (failed) {
      return;
    }
    m_udp->received.connect(&wpi::tsp::TimeSyncServer::UdpCallback, this);
    m_udp->StartRecv();
    m_listening = !failed;
  });
}

wpi::tsp::TimeSyncServer::~TimeSyncServer() {
  m_loopRunner.Stop();
}
