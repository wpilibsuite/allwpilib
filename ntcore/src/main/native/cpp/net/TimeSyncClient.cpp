// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "TimeSyncClient.hpp"

#include <array>
#include <chrono>
#include <utility>

#include "net/TimeSyncReceiver.hpp"
#include "net/TimeSyncStructs.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/struct/Struct.hpp"

using namespace std::chrono_literals;
using namespace wpi::net;

namespace {
constexpr auto ACQUISITION_INTERVAL = 10ms;
constexpr auto REPLY_TIMEOUT = 100ms;
constexpr auto TRACKING_INTERVAL = 250ms;
}  // namespace

void wpi::tsp::TimeSyncClient::Tick() {
  // SetNow() may cache one value timestamp for an entire robot loop.
  // All four exchange timestamps need live readings of the same time base.
  if (m_estimator.Advance(ClockReading::Now())) {
    m_callback(m_estimator.GetModel());
  }
  // Keep a single outstanding ping. During acquisition the next reply
  // restarts the timer early, so slow paths can still finish an exchange.
  m_lastPing.reset();
  m_timer->Start(m_estimator.GetModel().IsValid() ? TRACKING_INTERVAL
                                                  : REPLY_TIMEOUT);
  auto sentAt = ClockReading::Now();
  TspPing ping{TSP_VERSION, 1, static_cast<uint64_t>(sentAt.local.count())};
  std::array<uint8_t, wpi::util::Struct<TspPing>::GetSize()> pingData;
  wpi::util::PackStruct(pingData, ping);
  uv::Buffer pingBuf{pingData};
  int sent = m_udp->TrySend({&pingBuf, 1});

  if (static_cast<size_t>(sent) != pingData.size()) {
    WPI_WARNING(m_logger, "Could not send TSP ping");
    return;
  }

  m_lastPing = sentAt;
}

void wpi::tsp::TimeSyncClient::UdpCallback(std::span<const uint8_t> data,
                                           std::chrono::nanoseconds received) {
  if (data.size() != wpi::util::Struct<TspPong>::GetSize()) {
    WPI_WARNING(m_logger, "Invalid TSP pong size: {}", data.size());
    return;
  }
  auto pong = wpi::util::UnpackStruct<TspPong>(data);

  if (pong.version != TSP_VERSION) {
    WPI_WARNING(m_logger, "Invalid TSP pong version: {}", pong.version);
    return;
  }
  if (pong.message_id != 2) {
    WPI_WARNING(m_logger, "Invalid TSP pong message ID: {}", pong.message_id);
    return;
  }

  if (!m_lastPing ||
      pong.client_time != static_cast<uint64_t>(m_lastPing->local.count())) {
    return;
  }

  auto sample = ClockSample::Measure(pong.client_time, pong.server_receive_time,
                                     pong.server_send_time, received.count());
  if (!sample) {
    return;
  }
  // Pair at T1. On Linux, T4 can precede this callback by the time the
  // datagram spent waiting in the kernel receive queue.
  sample->steadyOffset = m_lastPing->steadyOffset;
  m_lastPing.reset();
  bool wasValid = m_estimator.GetModel().IsValid();
  if (m_estimator.Update(*sample)) {
    m_callback(m_estimator.GetModel());
  }
  if (!m_estimator.GetModel().IsValid()) {
    m_timer->Start(ACQUISITION_INTERVAL);
  } else if (!wasValid) {
    m_timer->Start(TRACKING_INTERVAL);
  }
}

wpi::tsp::TimeSyncClient::TimeSyncClient(
    wpi::util::Logger& logger, std::string_view server, unsigned int port,
    std::function<void(ClockModel)> callback)
    : m_logger{logger}, m_callback{std::move(callback)} {
  m_loopRunner.ExecSync([this, server, port](uv::Loop& loop) {
    m_udp = uv::Udp::Create(loop, AF_INET);
    m_timer = uv::Timer::Create(loop);
    if (!m_udp || !m_timer) {
      WPI_WARNING(m_logger, "Could not initialize UDP time sync");
      return;
    }

    bool failed = false;
    auto onError = m_udp->error.connect_scoped([&](uv::Error err) {
      failed = true;
      WPI_WARNING(m_logger, "TSP socket error: {}", err.str());
    });
    m_udp->Connect(server, port);
    if (failed) {
      return;
    }
    StartTimeSyncReceive(*m_udp, [this](auto data, const auto&, auto received) {
      UdpCallback(data, received);
    });
    if (failed) {
      return;
    }
    m_timer->timeout.connect(&TimeSyncClient::Tick, this);
    m_timer->Start(0ms);
    m_running = !failed && m_timer->IsActive();
  });
}

wpi::tsp::TimeSyncClient::~TimeSyncClient() {
  m_loopRunner.Stop();
}
