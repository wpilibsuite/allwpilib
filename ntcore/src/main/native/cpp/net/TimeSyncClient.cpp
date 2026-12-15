// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "TimeSyncClient.hpp"

#include <array>
#include <chrono>
#include <limits>
#include <mutex>
#include <numeric>
#include <utility>

#include "wpi/net/uv/Timer.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/struct/Struct.hpp"

using namespace wpi::net;

bool wpi::tsp::TimeSyncClient::UpdateStatistics(uint64_t pong_local_time,
                                                wpi::tsp::TspPing ping,
                                                wpi::tsp::TspPong pong) {
  constexpr auto MAX_TIME =
      static_cast<uint64_t>((std::numeric_limits<int64_t>::max)());
  auto t1 = ping.client_time;
  auto t2 = pong.server_receive_time;
  auto t3 = pong.server_send_time;
  auto t4 = pong_local_time;
  if (t4 > MAX_TIME || t3 > MAX_TIME || t4 < t1 || t3 < t2 ||
      t4 - t1 < t3 - t2) {
    WPI_WARNING(m_logger, "Invalid TSP timestamp values");
    return false;
  }
  // Subtract server residence time. Each signed difference fits even when
  // clocks have very different epochs. Their sum might not.
  auto rtt = (t4 - t1) - (t3 - t2);
  auto serverTimeOffsetNs =
      std::midpoint(static_cast<int64_t>(t2) - static_cast<int64_t>(t1),
                    static_cast<int64_t>(t3) - static_cast<int64_t>(t4));

  auto filtered = m_lastOffsets.Calculate(serverTimeOffsetNs);

  Metadata newMetadata;
  {
    std::lock_guard lock{m_metadataMutex};
    m_metadata.offset = filtered;
    m_metadata.rtt = rtt;
    ++m_metadata.pongsReceived;
    m_metadata.lastPongTime = pong_local_time;
    newMetadata = m_metadata;
  }

  if (m_callback) {
    m_callback(newMetadata);
  }
  return true;
}

void wpi::tsp::TimeSyncClient::Tick() {
  // Only replies to the most recent successfully sent ping are current.
  TspPing ping{TSP_VERSION, 1, static_cast<uint64_t>(nt::Now())};
  std::array<uint8_t, wpi::util::Struct<TspPing>::GetSize()> pingData;
  wpi::util::PackStruct(pingData, ping);
  uv::Buffer pingBuf{pingData};
  int sent = m_udp->TrySend({&pingBuf, 1});

  if (static_cast<size_t>(sent) != pingData.size()) {
    WPI_WARNING(m_logger, "Could not send TSP ping");
    return;
  }

  {
    std::lock_guard lock{m_metadataMutex};
    m_metadata.pingsSent++;
  }

  m_lastPing = ping;
}

void wpi::tsp::TimeSyncClient::UdpCallback(uv::Buffer& buf, size_t nbytes,
                                           const sockaddr& sender,
                                           unsigned flags) {
  uint64_t pong_local_time = nt::Now();

  if (nbytes != wpi::util::Struct<TspPong>::GetSize() ||
      (flags & UV_UDP_PARTIAL) != 0) {
    WPI_WARNING(m_logger, "Invalid TSP pong size: {}", nbytes);
    return;
  }

  auto pong = wpi::util::UnpackStruct<TspPong>(buf.bytes().first(nbytes));

  if (pong.version != TSP_VERSION) {
    WPI_WARNING(m_logger, "Invalid TSP pong version: {}", pong.version);
    return;
  }
  if (pong.message_id != 2) {
    WPI_WARNING(m_logger, "Invalid TSP pong message ID: {}", pong.message_id);
    return;
  }

  if (!m_lastPing || pong.client_time != m_lastPing->client_time) {
    return;
  }

  if (UpdateStatistics(pong_local_time, *m_lastPing, pong)) {
    m_lastPing.reset();
  }
}

wpi::tsp::TimeSyncClient::TimeSyncClient(wpi::util::Logger& logger,
                                         std::string_view server,
                                         unsigned int remote_port,
                                         std::chrono::milliseconds ping_delay,
                                         std::function<void(Metadata)> callback)
    : m_logger{logger}, m_callback{std::move(callback)} {
  m_loopRunner.ExecSync(
      [this, server, remote_port, ping_delay](uv::Loop& loop) {
        m_udp = uv::Udp::Create(loop, AF_INET);
        auto timer = uv::Timer::Create(loop);
        if (!m_udp || !timer) {
          WPI_WARNING(m_logger, "Could not initialize UDP time sync");
          return;
        }

        bool failed = false;
        auto onError = m_udp->error.connect_scoped([&](uv::Error err) {
          failed = true;
          WPI_WARNING(m_logger, "TSP socket error: {}", err.str());
        });
        m_udp->Connect(server, remote_port);
        if (failed) {
          return;
        }
        m_udp->received.connect(&TimeSyncClient::UdpCallback, this);
        m_udp->StartRecv();
        if (failed) {
          return;
        }
        timer->timeout.connect(&TimeSyncClient::Tick, this);
        timer->Start(uv::Timer::Time{0}, ping_delay);
      });
}

int64_t wpi::tsp::TimeSyncClient::GetOffset() {
  std::lock_guard lock{m_metadataMutex};
  return m_metadata.offset;
}

wpi::tsp::TimeSyncClient::Metadata wpi::tsp::TimeSyncClient::GetMetadata() {
  std::lock_guard lock{m_metadataMutex};
  return m_metadata;
}

wpi::tsp::TimeSyncClient::~TimeSyncClient() {
  m_loopRunner.Stop();
}
