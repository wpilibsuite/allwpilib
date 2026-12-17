// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "TimeSyncServer.hpp"

#include <array>
#include <chrono>

#include "net/TimeSyncReceiver.hpp"
#include "net/TimeSyncStructs.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/struct/Struct.hpp"
#include "wpi/util/timestamp.hpp"

using namespace wpi::net;

void wpi::tsp::TimeSyncServer::UdpCallback(std::span<const uint8_t> data,
                                           const sockaddr& sender,
                                           std::chrono::nanoseconds received) {
  if (data.size() != wpi::util::Struct<TspPing>::GetSize()) {
    WPI_WARNING(m_logger, "Invalid TSP ping size: {}", data.size());
    return;
  }
  auto ping = wpi::util::UnpackStruct<TspPing>(data);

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
  wpi::util::PackStruct(pongData,
                        TspPong{ping, static_cast<uint64_t>(received.count()),
                                static_cast<uint64_t>(util::Now())});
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
    StartTimeSyncReceive(*m_udp,
                         [this](auto data, const auto& sender, auto received) {
                           UdpCallback(data, sender, received);
                         });
    m_listening = !failed;
  });
}

wpi::tsp::TimeSyncServer::~TimeSyncServer() {
  m_loopRunner.Stop();
}
