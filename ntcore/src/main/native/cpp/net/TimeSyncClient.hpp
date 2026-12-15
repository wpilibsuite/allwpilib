// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <string_view>

#include "net/TimeSyncStructs.hpp"
#include "wpi/net/EventLoopRunner.hpp"
#include "wpi/net/uv/Buffer.hpp"
#include "wpi/net/uv/Udp.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/static_circular_buffer.hpp"

namespace wpi::tsp {

template <size_t MaxBuffer>
class TimeMedianFilter {
 public:
  /**
   * Adds a measurement and returns the window median, rounding half integers
   * away from zero.
   *
   * @param measurement Time offset in nanoseconds.
   * @return Filtered time offset in nanoseconds.
   */
  int64_t Calculate(int64_t measurement) {
    m_buffer.push_back(measurement);

    size_t n = m_buffer.size();
    std::copy(m_buffer.begin(), m_buffer.end(), m_sorted.begin());
    std::sort(m_sorted.begin(), m_sorted.begin() + n);

    // Midpoint index. If odd, this is to the right of the midpoint
    size_t mid = n / 2;

    if (n % 2 == 1) {
      // Odd number of total elements -- index directly in
      return m_sorted[mid];
    } else {
      // midpoint avoids overflow and rounds toward the lower value.
      auto lower = m_sorted[mid - 1];
      auto upper = m_sorted[mid];
      auto median = std::midpoint(lower, upper);
      if (median >= 0 && (lower % 2 == 0) != (upper % 2 == 0)) {
        ++median;
      }
      return median;
    }
  }

 private:
  wpi::util::static_circular_buffer<int64_t, MaxBuffer> m_buffer;
  std::array<int64_t, MaxBuffer> m_sorted;
};

class TimeSyncClient {
 public:
  struct Metadata {
    /** Offset added to local timestamps to get server time, in nanoseconds. */
    int64_t offset{0};
    /** Full round-trip time in nanoseconds. */
    int64_t rtt{0};
    size_t pingsSent{0};
    size_t pongsReceived{0};
    /** Local receive timestamp of the last pong, in nanoseconds. */
    uint64_t lastPongTime{0};
  };

  /**
   * Starts a client and sends the first ping immediately.
   *
   * @param logger Logger for protocol errors.
   * @param server IPv4 address of the connected NetworkTables server.
   * @param remote_port UDP port of the server.
   * @param ping_delay Time between pings.
   * @param callback Called on the UDP loop for each valid reply.
   */
  TimeSyncClient(wpi::util::Logger& logger, std::string_view server,
                 unsigned int remote_port, std::chrono::milliseconds ping_delay,
                 std::function<void(Metadata)> callback);
  /** Stops the UDP loop before destroying callback state. */
  ~TimeSyncClient();

  /**
   * Gets the current filtered time offset.
   *
   * @return Offset in nanoseconds, added to local time to get server time.
   */
  int64_t GetOffset();
  /**
   * Gets a snapshot of the time-sync statistics.
   *
   * @return Metadata with all time values expressed in nanoseconds.
   */
  Metadata GetMetadata();

  /**
   * Updates the estimate from a ping/pong pair. Invalid timestamp ranges are
   * ignored. Must be called on the client's UDP loop, or while it is idle.
   *
   * @param pong_local_time Local receive time in nanoseconds.
   * @param ping Sent ping.
   * @param pong Received pong.
   * @return True if the timestamps were valid.
   */
  bool UpdateStatistics(uint64_t pong_local_time, wpi::tsp::TspPing ping,
                        wpi::tsp::TspPong pong);

 private:
  wpi::util::Logger& m_logger;

  std::function<void(Metadata)> m_callback;

  std::mutex m_metadataMutex;
  Metadata m_metadata;

  std::optional<TspPing> m_lastPing;

  // The NT client sends one ping per second.
  TimeMedianFilter<30> m_lastOffsets{};

  wpi::net::EventLoopRunner m_loopRunner;
  std::shared_ptr<wpi::net::uv::Udp> m_udp;

  void Tick();

  void UdpCallback(wpi::net::uv::Buffer& buf, size_t nbytes,
                   const sockaddr& sender, unsigned flags);
};

}  // namespace wpi::tsp
