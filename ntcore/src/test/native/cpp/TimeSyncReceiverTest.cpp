// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "net/TimeSyncReceiver.hpp"

#include <array>
#include <chrono>
#include <future>
#include <string>
#include <thread>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "TimeSyncTestPeer.hpp"
#include "net/ReceiveClock.hpp"
#include "net/TimeSyncClient.hpp"
#include "net/TimeSyncServer.hpp"
#include "wpi/nt/ntcore_cpp.hpp"

#ifdef __linux__
#include <sys/socket.h>
#endif

using namespace std::chrono_literals;
using std::chrono::nanoseconds;
using namespace wpi::tsp;

namespace {
constexpr ReceiveClock::Realtime WALL{1'700'000'000s};

ReceiveClock::Reading Reading(nanoseconds now,
                              ReceiveClock::Realtime epoch = WALL) {
  return {now - 10ns, now, epoch + now + 10ns, now + 20ns};
}
}  // namespace

TEST_CASE("TSP converts kernel receive times to the NT clock",
          "[ntcore][time-sync-protocol]") {
  ReceiveClock clock{Reading(1ms)};
  auto reading = Reading(3ms);
  CHECK(clock.Convert(WALL + 2ms + 1ns, reading) == 2ms + 1ns);
  CHECK(clock.Convert({}, reading) == reading.now);
  CHECK(clock.Convert(WALL + 1ms - 1ns, reading) == reading.now);
  CHECK(clock.Convert(WALL + 3ms + 5ns, reading) == reading.now);
  CHECK(clock.Convert(WALL + 4ms, reading) == reading.now);
  auto later = Reading(102ms);
  CHECK(clock.Convert(later.realtime - 100ms, later) == 2ms + 10ns);
  CHECK(clock.Convert(later.realtime - 100ms - 1ns, later) == later.now);
}

TEST_CASE("TSP discards ambiguous timestamps across a realtime step",
          "[ntcore][time-sync-protocol]") {
  ReceiveClock clock{Reading(1ms)};
  auto epoch = WALL + GENERATE(-500us, 500us);
  CHECK(clock.Convert(WALL + 1100us, Reading(2ms, epoch)) == 2ms);
  CHECK(clock.Convert(epoch + 1900us, Reading(2100us, epoch)) == 2100us);
  CHECK(clock.Convert(epoch + 2200us, Reading(2300us, epoch)) == 2200us);
}

TEST_CASE("TSP falls back to NT time if the clocks cannot be correlated",
          "[ntcore][time-sync-protocol]") {
  ReceiveClock clock{Reading(1ms)};
  auto reading = Reading(2ms);
  SECTION("Overridden NT clock") {
    reading.now = 42ns;
  }
  SECTION("Preempted clock read") {
    reading.after += 20us;
  }
  CHECK(clock.Convert(WALL + 1500us, reading) == reading.now);
  CHECK(clock.Convert(WALL + 2500us, Reading(3ms)) == 3ms);
  CHECK(clock.Convert(WALL + 3500us, Reading(4ms)) == 3500us);
}

#if defined(__linux__) && defined(SO_TIMESTAMPNS_NEW)
TEST_CASE("TSP timestamps datagrams while the loop is delayed",
          "[ntcore][time-sync-protocol]") {
  using namespace wpi::net;
  bool connected = GENERATE(false, true);
  bool timestamps = GENERATE(true, false);
  CAPTURE(connected, timestamps);
  TimeSyncTestPeer peer;
  std::array<std::promise<nanoseconds>, 2> packets;
  int enabled = 0;
  int disableResult = 0;
  unsigned int port = 0;
  EventLoopRunner runner;
  runner.ExecSync([&](auto& loop) {
    auto udp = uv::Udp::Create(loop, AF_INET);
    if (connected) {
      udp->Connect("127.0.0.1", peer.GetPort());
    } else {
      udp->Bind("127.0.0.1", 0);
    }
    std::string address;
    uv::AddrToName(udp->GetSock(), &address, &port);
    StartTimeSyncReceive(*udp,
                         [&](auto data, const auto&, nanoseconds received) {
                           if (data.size() == 1 && data[0] < packets.size()) {
                             packets[data[0]].set_value(received);
                           }
                         });
    uv_os_fd_t fd;
    socklen_t size = sizeof(enabled);
    if (uv_fileno(udp->GetRawHandle(), &fd) != 0) {
      return;
    }
    if (getsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS_NEW, &enabled, &size) < 0) {
      enabled = -1;
    } else if (enabled && !timestamps) {
      // Simulate recvmsg() returning a packet without timestamp metadata.
      int off = 0;
      disableResult =
          setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS_NEW, &off, sizeof(off));
    }
  });
  REQUIRE(port != 0);
  if (enabled < 0) {
    SKIP("Kernel lacks nanosecond socket timestamps");
  }
  REQUIRE(enabled == 1);
  REQUIRE(disableResult == 0);

  // Both callbacks run after release. Only kernel timestamps can distinguish
  // which packet was already queued at the midpoint.
  nanoseconds midpoint{};
  nanoseconds release{};
  runner.ExecSync([&](auto&) {
    peer.Send(std::array<uint8_t, 1>{0}, port);
    std::this_thread::sleep_for(5ms);
    midpoint = nanoseconds{wpi::nt::Now()};
    std::this_thread::sleep_for(5ms);
    peer.Send(std::array<uint8_t, 1>{1}, port);
    std::this_thread::sleep_for(5ms);
    release = nanoseconds{wpi::nt::Now()};
  });
  auto first = packets[0].get_future();
  auto second = packets[1].get_future();
  REQUIRE(first.wait_for(2s) == std::future_status::ready);
  REQUIRE(second.wait_for(2s) == std::future_status::ready);
  if (!timestamps) {
    CHECK(first.get() >= release);
    CHECK(second.get() >= release);
    return;
  }
  CHECK(first.get() < midpoint);
  auto received = second.get();
  CHECK(received > midpoint);
  CHECK(received < release);
}

TEST_CASE("TSP receives replies after a connected UDP port error",
          "[ntcore][time-sync-protocol]") {
  wpi::util::Logger logger;
  auto port = TimeSyncTestPeer{}.GetPort();
  std::promise<void> first;
  auto ready = first.get_future();
  bool reported = false;
  TimeSyncClient client{logger, "127.0.0.1", port, [&](ClockModel model) {
                          if (!reported && model.IsValid()) {
                            reported = true;
                            first.set_value();
                          }
                        }};
  // Let at least one ping hit the closed port before starting the server.
  std::this_thread::sleep_for(200ms);
  TimeSyncServer server{logger, "127.0.0.1", port};
  REQUIRE(server.IsListening());
  REQUIRE(ready.wait_for(3s) == std::future_status::ready);
}
#endif
