// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

// Standalone Linux bench driver. Use only on a dedicated disabled XRP.
#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string_view>
#include <thread>

#include "BenchmarkEcho.hpp"
#include "wpi/net/BluetoothLEPacketClient.hpp"
#include "wpi/net/uv/Loop.hpp"

using namespace wpi::net;
using std::chrono::duration_cast;
using std::chrono::microseconds;
using std::chrono::steady_clock;
using std::chrono::system_clock;

int main(int argc, char** argv) {
  if (argc != 4 || std::string_view{argv[1]} != "--disabled") {
    std::fprintf(stderr,
                 "ble_reconnect --disabled PUBLIC_ADDRESS "
                 "rapid|same|steady|burst|gatt\n");
    return 2;
  }
  std::string_view mode = argv[3];
  if (mode != "rapid" && mode != "same" && mode != "steady" &&
      mode != "burst" && mode != "gatt") {
    return 2;
  }
  auto loop = uv::Loop::Create();
  auto start = steady_clock::now();
  auto now = [&]() -> int64_t {
    return duration_cast<microseconds>(steady_clock::now() - start).count();
  };
  int64_t ready = 0;
  bool failed = false;
  bool echoed = false;
  std::unique_ptr<wpilibxrp::bench::BenchmarkEcho> attempt;
  auto client = BluetoothLEPacketClient::Create(
      *loop,
      [&](auto p) {
        // This workload expects full sensor status with timing and no command
        // ACK.
        if (p.size() != 87 || p[2] || !(p[3] & 8) || (p[3] & 16)) {
          failed = true;
          return;
        }
        auto word = [&](int i) { return p[i] * 256 + p[i + 1]; };
        int age = word(85);
        auto received = now();
        echoed |= attempt && attempt->Matches(word(83), age, received);
        std::printf("R %" PRId64 " %d %d %d %zu\n", received, word(0), word(83),
                    age, p.size());
      },
      [&](const auto& s) {
        std::fprintf(stderr, "%" PRId64 " %d %s %s\n", now(),
                     static_cast<int>(s.transport), s.status.c_str(),
                     s.error.c_str());
        if (s.connected && !ready) {
          ready = now();
          std::printf("C %" PRId64 " %d\n", ready,
                      static_cast<int>(s.transport));
        }
        if (!s.connected && !s.connecting && s.targetConfigured) {
          failed = true;
        }
      });
  if (!client) {
    return 2;
  }
  BluetoothLEPacketClientConfig config;
  config.address = argv[2];
  config.addressType = BluetoothAddressType::PUBLIC;
  config.preferL2CAP = mode != "gatt";
  config.minReceivePacketSize = 92;
  config.gattServiceUuid = "7d2ea28a-f7bd-485d-9d6a-2c3f0b214a3f";
  config.gattControlCharacteristicUuid = "7d2ea28b-f7bd-485d-9d6a-2c3f0b214a3f";
  config.gattStatusCharacteristicUuid = "7d2ea28c-f7bd-485d-9d6a-2c3f0b214a3f";
  config.gattPsmCharacteristicUuid = "7d2ea28d-f7bd-485d-9d6a-2c3f0b214a3f";
  int result = 0;
  for (int i = 0; i < (mode == "same" ? 20 : 1); ++i) {
    ready = 0;
    failed = echoed = false;
    attempt = std::make_unique<wpilibxrp::bench::BenchmarkEcho>();
    start = steady_clock::now();
    std::fprintf(
        stderr, "BEGIN %d %" PRId64 " %" PRId64 "\n", i,
        static_cast<int64_t>(
            duration_cast<microseconds>(system_clock::now().time_since_epoch())
                .count()),
        static_cast<int64_t>(
            duration_cast<microseconds>(start.time_since_epoch()).count()));
    std::printf("BEGIN %d\n", i);
    if (!client->Connect(config)) {
      return 2;
    }
    int64_t length = mode == "steady"  ? 190000000
                     : mode == "burst" ? 9000000
                                       : 220000;
    int64_t next = 0;
    uint16_t seq = 0;
    while (!failed && now() < (ready ? ready + length + 500000 : 16000000)) {
      loop->Run(uv::Loop::Mode::NO_WAIT);
      auto t = now();
      auto elapsed = t - ready;
      if (ready && !failed && t >= next && elapsed < length) {
        uint8_t packet[19] = {static_cast<uint8_t>(seq >> 8),
                              static_cast<uint8_t>(seq), 0, 1, 255};
        bool accepted = client->Send(packet);
        attempt->Submit(seq, t, accepted);
        std::printf("S %" PRId64 " %u %d\n", t, static_cast<unsigned>(seq++),
                    accepted);
        int64_t interval =
            mode == "burst" && elapsed > 2000000 && elapsed < 6000000
                ? (elapsed < 4000000 ? 10000 : 5000)
                : 20000;
        next = next ? std::max(t + 1000, next + interval) : t + interval;
      }
      std::this_thread::sleep_for(microseconds{250});
    }
    result = failed || !echoed;
    std::fprintf(stderr, "END %" PRId64 "\n", now());
    client->Disconnect();
    for (int j = 0; j < 6; ++j) {
      loop->Run(uv::Loop::Mode::NO_WAIT);
    }
    std::fprintf(stderr, "CLOSED %" PRId64 "\n", now());
    std::fflush(stdout);
    if (result) {
      break;
    }
  }
  client.reset();
  loop->Run();
  return result;
}
