// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <endian.h>

#include "wpi/net/BluetoothLEPacketClient.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/print.hpp"

// Use connected packet sockets and a minimal ATT server to cancel or replace
// connections from each progress callback without Bluetooth hardware.
struct Connection {
  int socket;
  int peer;
  bool gatt = false;
  uint8_t addressLastByte = 0;
  uint16_t psm = 0;
};

struct BluetoothAddress {
  sa_family_t family;
  uint16_t psm;
  uint8_t address[6];
  uint16_t cid;
  uint8_t type;
};

static std::vector<Connection> connections;
static std::string scenario;
static bool blockSend;

// The expired-send scenario runs in its own process. Advance monotonic time
// only after the fake socket has rejected the first write with EAGAIN.
static thread_local bool expireSend;
extern "C" int clock_gettime(clockid_t clock, timespec* value) noexcept {
  int result = syscall(SYS_clock_gettime, clock, value);
  if (result == 0 && clock == CLOCK_MONOTONIC && expireSend) {
    value->tv_sec += 3600;
  }
  return result;
}
static std::vector<int> operations;
static uint8_t published = 0x81;
static bool validEndpoint = true;
static bool encrypted = false;
static int upgrades = 0;

// Interpose the worker's read-only bond lookup, never contact the host daemon.
namespace wpi::net::linuxbluetooth {
bool HasBlueZBond(std::string_view target, BluetoothAddressType type,
                  std::string_view local) {
  return target == "AA:BB:CC:DD:EE:01" &&
         type == BluetoothAddressType::RANDOM && local == "00:00:00:00:00:09" &&
         scenario.starts_with("psm-bond");
}
}  // namespace wpi::net::linuxbluetooth

extern "C" int getsockopt(int fd, int level, int option, void* value,
                          socklen_t* size) noexcept {
  auto real = reinterpret_cast<int (*)(int, int, int, void*, socklen_t*)>(
      dlsym(RTLD_NEXT, "getsockopt"));
  if (scenario.starts_with("psm-") && !connections.empty()) {
    auto& last = connections.back();
    if (level == 274 && option == 4 && *size >= 2 &&
        scenario.starts_with("psm-bond")) {
      auto security = static_cast<uint8_t*>(value);
      security[0] = encrypted ? 2 : 1;
      security[1] = encrypted ? 16 : 0;
      return 0;
    }
    if (level == 6 && option == 2 && *size >= 2) {
      *static_cast<uint16_t*>(value) =
          scenario == "psm-lost" && !last.gatt && last.socket == fd ? 2 : 1;
      return 0;
    }
    if (scenario == "psm-retry" && level == SOL_SOCKET && option == SO_ERROR &&
        connections.size() == 1) {
      *static_cast<int*>(value) = ECONNRESET;
      return 0;
    }
    if (scenario == "psm-async" && level == SOL_SOCKET && option == SO_ERROR &&
        !last.gatt && last.socket == fd) {
      *static_cast<int*>(value) = ECONNREFUSED;
      return 0;
    }
  }
  return real(fd, level, option, value, size);
}

extern "C" int getsockname(int fd, sockaddr* addr, socklen_t* size) noexcept {
  auto real = reinterpret_cast<int (*)(int, sockaddr*, socklen_t*)>(
      dlsym(RTLD_NEXT, "getsockname"));
  if (scenario.starts_with("psm-") && *size >= sizeof(BluetoothAddress) &&
      !connections.empty() && connections.back().socket == fd) {
    *reinterpret_cast<BluetoothAddress*>(addr) = {AF_BLUETOOTH, 0, {9}, 4, 1};
    *size = sizeof(BluetoothAddress);
    return 0;
  }
  return real(fd, addr, size);
}

extern "C" int socket(int domain, int type, int protocol) {
  auto real =
      reinterpret_cast<int (*)(int, int, int)>(dlsym(RTLD_NEXT, "socket"));
  if (domain != AF_BLUETOOTH) {
    return real(domain, type, protocol);
  }
  int sockets[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, sockets) < 0) {
    return -1;
  }
  connections.push_back({sockets[0], sockets[1]});
  return sockets[0];
}

extern "C" int bind(int fd, const sockaddr* address, socklen_t size) {
  auto real = reinterpret_cast<int (*)(int, const sockaddr*, socklen_t)>(
      dlsym(RTLD_NEXT, "bind"));
  if (address->sa_family == AF_BLUETOOTH && scenario.starts_with("psm-")) {
    auto& local = *reinterpret_cast<const BluetoothAddress*>(address);
    if (!local.cid) {
      validEndpoint &= local.address[0] == 9 && local.type == 1;
    }
  }
  return address->sa_family == AF_BLUETOOTH ? 0 : real(fd, address, size);
}

extern "C" int connect(int fd, const sockaddr* address, socklen_t size) {
  auto real = reinterpret_cast<int (*)(int, const sockaddr*, socklen_t)>(
      dlsym(RTLD_NEXT, "connect"));
  if (address->sa_family != AF_BLUETOOTH) {
    return real(fd, address, size);
  }
  connections.back().psm =
      reinterpret_cast<const BluetoothAddress*>(address)->psm;
  connections.back().gatt =
      reinterpret_cast<const BluetoothAddress*>(address)->cid == 4;
  connections.back().addressLastByte =
      reinterpret_cast<const BluetoothAddress*>(address)->address[0];
  if (scenario.starts_with("psm-")) {
    validEndpoint &=
        connections.back().addressLastByte == 1 &&
        reinterpret_cast<const BluetoothAddress*>(address)->type == 2;
    if (!connections.back().gatt) {
      operations.push_back(le16toh(connections.back().psm));
      if (scenario == "psm-refused") {
        errno = ECONNREFUSED;
        return -1;
      }
      if (scenario == "psm-inline") {
        return 0;
      }
    }
  }
  if (scenario.starts_with("send-") || scenario.starts_with("destroy-") ||
      scenario.starts_with("overtake-") || scenario.starts_with("invalid-") ||
      scenario.starts_with("receive-") || scenario.starts_with("disconnect-")) {
    return 0;
  }
  errno = scenario.ends_with("fallback") && connections.size() == 1
              ? EPROTONOSUPPORT
              : EINPROGRESS;
  return -1;
}

extern "C" int setsockopt(int fd, int level, int option, const void* value,
                          socklen_t size) {
  auto real = reinterpret_cast<int (*)(int, int, int, const void*, socklen_t)>(
      dlsym(RTLD_NEXT, "setsockopt"));
  if (level == 274 && option == 4 && *static_cast<const uint8_t*>(value) == 2 &&
      connections.back().gatt) {
    encrypted = true;
    ++upgrades;
  }
  return level == 274 ? 0 : real(fd, level, option, value, size);
}

extern "C" ssize_t send(int fd, const void* data, size_t size, int flags) {
  if (blockSend) {
    blockSend = false;
    errno = EAGAIN;
    return -1;
  }
  auto real = reinterpret_cast<ssize_t (*)(int, const void*, size_t, int)>(
      dlsym(RTLD_NEXT, "send"));
  auto connection = std::find_if(connections.rbegin(), connections.rend(),
                                 [=](auto& c) { return c.socket == fd; });
  ssize_t result = real(fd, data, size, flags);
  if (connection == connections.rend() || !connection->gatt || result <= 0) {
    return result;
  }

  auto pdu = std::span{static_cast<const uint8_t*>(data), size};
  std::vector<uint8_t> response;
  switch (pdu[0]) {
    case 0x02:  // Exchange MTU
      if (scenario.starts_with("att-")) {
        if (scenario == "att-crossed") {
          const uint8_t request[] = {0x02, 23, 0};
          real(connection->peer, request, sizeof(request), MSG_NOSIGNAL);
        }
        const uint8_t early[] = {0x1b, 0, 0, 1};
        real(connection->peer, early, sizeof(early), MSG_NOSIGNAL);
        const uint8_t wrong[] = {1, 0x12, 1, 0, 6};
        real(connection->peer, wrong, sizeof(wrong), MSG_NOSIGNAL);
      }
      if (scenario.starts_with("att-mtu-")) {
        auto mtu = std::stoi(scenario.substr(8));
        response = {3, static_cast<uint8_t>(mtu),
                    static_cast<uint8_t>(mtu >> 8)};
        break;
      }
      if (scenario == "psm-small" || scenario == "psm-capacity") {
        response = {3, 23, 0};
        break;
      }
      response = scenario.ends_with("error")
                     ? std::vector<uint8_t>{0x03}
                     : std::vector<uint8_t>{0x03, 0x05, 0x02};
      break;
    case 0x06:  // Find service, handles 1 through 6
      if (scenario == "att-reversed" && size == 9) {
        response = {7, 10, 0, 9, 0};
      } else if (scenario == "att-empty-packet" && size == 23 &&
                 pdu[7] != 0xfb) {
        response = {7, 6, 0, 6, 0};
      } else if (scenario.ends_with("-empty-gatt") && size == 9) {
        // A static GATT service can consist of just its declaration.
        response = {7, 10, 0, 10, 0};
      } else if ((scenario == "att-changed" || scenario == "psm-changed") &&
                 size == 9) {
        response = {7, 10, 0, 13, 0};
      } else if (size == 9 || pdu[7] == 0xfb) {
        response = {1, 6, 1, 0, 0x0a};
      } else {
        response = {0x07, 1, 0, 6, 0};
        if (scenario == "att-duplicate-cccd") {
          response[3] = 7;
        }
        if (scenario.starts_with("psm-") && scenario != "psm-absent" &&
            scenario != "psm-early-shrink") {
          response[3] = scenario == "psm-duplicate" ? 10 : 8;
        }
      }
      break;
    case 0x08:  // Read characteristic declarations
      if (scenario == "psm-fresh" && pdu[1] == 8) {
        validEndpoint = false;  // Searching only the already known final value.
      }
      if (scenario == "psm-retained" && pdu[1] == 2) {
        response = {9, 21};
        for (uint8_t id : {2, 3}) {
          response.insert(response.end(),
                          {static_cast<uint8_t>(id * 2 - 2), 0,
                           static_cast<uint8_t>(id == 2 ? 4 : 16),
                           static_cast<uint8_t>(id * 2 - 1), 0, id});
          response.insert(response.end(), 15, 0);
        }
      } else if (scenario.starts_with("psm-") && pdu[1] < 11 &&
                 pdu[1] <= pdu[3] - 1) {
        uint8_t handle = pdu[1] <= 2   ? 2
                         : pdu[1] <= 4 ? 4
                         : pdu[1] <= 7 ? 7
                                       : 9;
        uint8_t uuid = handle == 2 ? 2 : handle == 4 ? 3 : 4;
        uint8_t flags = uuid == 2                      ? 4
                        : uuid == 3                    ? 16
                        : scenario == "psm-unreadable" ? 0
                                                       : 2;
        if (handle > pdu[3]) {
          response = {1, 8, pdu[1], 0, 10};
        } else {
          response = {9, 21,    handle,
                      0, flags, static_cast<uint8_t>(handle + 1),
                      0, uuid};
          response.insert(response.end(), 15, 0);
        }
      } else if (pdu[1] == 11) {
        response = {9, 7, 11, 0, 32, 12, 0, 5, 42};
      } else if (scenario == "att-short" && pdu[1] == 2) {
        response = {9, 7, 2, 0, 4, 3, 0, 2, 42, 4, 0, 16, 5, 0, 3, 42};
      } else if (pdu[1] > 4) {
        response = {0x01, 0x08, pdu[1], 0, 0x0a};
      } else {
        response = {0x09, 21};
        for (uint8_t uuid : {2, 3}) {
          if (scenario == "att-mtu-23" && (pdu[1] == 2) != (uuid == 2)) {
            continue;
          }
          uint8_t handle = 2 * (uuid - 1);
          response.insert(response.end(),
                          {handle, 0, static_cast<uint8_t>(uuid == 2 ? 4 : 16),
                           static_cast<uint8_t>(handle + 1), 0, uuid});
          response.insert(response.end(), 15, 0);
          if (scenario == "att-properties") {
            response[response.size() - 19] = 8;
          }
          if (scenario == "att-handles") {
            response[response.size() - 18] = handle;
          }
        }
      }
      break;
    case 0x0a:
      operations.push_back(-1);
      validEndpoint &= size == 3 && pdu[1] == 8 && !pdu[2];
      response = {0x0b, published, 0};
      if (scenario == "psm-changed") {
        const uint8_t changed[] = {0x1d, 12, 0, 8, 0, 8, 0};
        real(connection->peer, changed, sizeof(changed), MSG_NOSIGNAL);
      }
      if (scenario == "psm-empty") {
        response = {0x0b};
      }
      if (scenario == "psm-byte") {
        response.pop_back();
      }
      if (scenario == "psm-long") {
        response.push_back(0);
      }
      if (scenario == "psm-zero") {
        response[1] = 0;
      }
      if (scenario == "psm-sig") {
        response[1] = 127;
      }
      if (scenario == "psm-large") {
        response[2] = 1;
      }
      if (scenario == "psm-denied" || scenario == "psm-capacity") {
        response = {1, 10, 8, 0, 17};
      }
      if (scenario == "psm-out-of-sync") {
        response = {1, 10, 8, 0, 0x12};
      }
      if (scenario == "psm-security" || scenario == "psm-bond-refused" ||
          (scenario == "psm-bond" && !encrypted)) {
        response = {1, 10, 8, 0, 15};
      }
      break;
    case 0x04:  // Notification descriptor at handle 6
      if (scenario == "att-duplicate-cccd") {
        response = {5, 1, 6, 0, 2, 41, 7, 0, 2, 41};
      } else if (scenario == "att-descriptor") {
        response = {5, 1, 5, 0, 2, 41};
      } else if (pdu[1] == 13) {
        response = {5, 1, 13, 0, 2, 41};
      } else if (scenario == "att-short") {
        response = {5, 2,    6, 0,    0xfb, 0x34, 0x9b, 0x5f, 0x80, 0,
                    0, 0x80, 0, 0x10, 0,    0,    2,    41,   0,    0};
      } else {
        response = {0x05, 1, 6, 0, 0x02, 0x29};
      }
      break;
    case 0x12:  // Enable notifications
      if (scenario.starts_with("psm-") && pdu[1] != 13) {
        operations.push_back(-2);
      }
      if (scenario == "psm-changed") {
        validEndpoint &= size == 5 && pdu[1] == 13 && pdu[3] == 2;
      }
      if (scenario.ends_with("-early-shrink")) {
        // Exercise the interval between the capacity check and readiness.
        const uint8_t request[] = {0x02, 23, 0};
        real(connection->peer, request, sizeof(request), MSG_NOSIGNAL);
      }
      response = {0x13};
      if (scenario == "att-write") {
        response.push_back(0);
      }
      break;
    default:
      return result;
  }
  real(connection->peer, response.data(), response.size(), MSG_NOSIGNAL);
  return result;
}

static int RunSendRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  auto client = BluetoothLEPacketClient::Create(*loop, [](auto) {});
  auto timer = uv::Timer::Create(loop);
  bool oldAccepted = false;
  bool newAccepted = false;
  bool full = false;
  timer->timeout.connect([&] {
    BluetoothLEPacketClientConfig config;
    config.address = "AA:BB:CC:DD:EE:01";
    config.psm = 0x81;
    client->Connect(config);
    const uint8_t oldPacket[] = {0x12, 0x34};
    if (scenario == "send-blocked") {
      blockSend = true;
      oldAccepted = client->Send(oldPacket, BluetoothPacketSendMode::QUEUED);
    } else {
      // Keep the loop busy while the old send waits in its async queue.
      std::thread worker{[&] {
        oldAccepted =
            client->Send(oldPacket, scenario == "send-queued"
                                        ? BluetoothPacketSendMode::QUEUED
                                        : BluetoothPacketSendMode::BEST_EFFORT);
      }};
      worker.join();
    }

    config.address = "AA:BB:CC:DD:EE:02";
    client->Connect(config);
    const uint8_t newPacket[] = {0x56, 0x78};
    std::thread worker{[&] {
      newAccepted = client->Send(newPacket, BluetoothPacketSendMode::QUEUED);
      full = !client->Send(newPacket, BluetoothPacketSendMode::QUEUED);
    }};
    worker.join();
    timer->Close();
  });
  timer->Start(uv::Timer::Time{0});
  auto deadline = uv::Timer::Create(loop);
  deadline->timeout.connect([&] { loop->Stop(); });
  deadline->Start(uv::Timer::Time{50});
  loop->Run();

  bool passed = oldAccepted && newAccepted && full && connections.size() == 2 &&
                client->GetStatus().connected;
  if (connections.size() == 2) {
    uint8_t packet[32];
    passed &= recv(connections[0].peer, packet, sizeof(packet), 0) == 0;
    auto received = recv(connections[1].peer, packet, sizeof(packet), 0);
    passed &= received == 2 && packet[0] == 0x56 && packet[1] == 0x78;
    received = recv(connections[1].peer, packet, sizeof(packet), 0);
    passed &= received < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
    // Draining the current send must also release its queue reservation.
    const uint8_t finalPacket[] = {0x9a};
    passed &= client->Send(finalPacket, BluetoothPacketSendMode::QUEUED);
    loop->Run(uv::Loop::Mode::NO_WAIT);
    passed &= recv(connections[1].peer, packet, sizeof(packet), 0) == 1 &&
              packet[0] == 0x9a;
  }
  wpi::util::println(
      "{}: old_accepted={:d} new_accepted={:d} full={:d} passed={:d}", scenario,
      oldAccepted, newAccepted, full, passed);
  client.reset();
  loop->Run(uv::Loop::Mode::NO_WAIT);
  loop->Walk([](auto& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  return passed ? 0 : 1;
}

static int RunExpiredSendRegression() {
  using namespace wpi::net;
  using namespace std::chrono_literals;
  auto loop = uv::Loop::Create();
  auto client = BluetoothLEPacketClient::Create(*loop, [](auto) {});
  bool passed = false;
  uv::Timer::SingleShot(*loop, 0ms, [&] {
    BluetoothLEPacketClientConfig config;
    config.address = "AA:BB:CC:DD:EE:01";
    config.psm = 0x81;
    client->Connect(config);
    const uint8_t command[] = {1};
    auto deadline = std::chrono::steady_clock::now() + 30min;
    blockSend = true;
    passed = client->SendQueuedUntil(command, deadline) && !blockSend;
    expireSend = true;
    passed &= !client->SendQueuedUntil(command, deadline);
  });
  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }
  const uint8_t next[] = {2};
  passed &= client->Send(next);
  loop->Run(uv::Loop::Mode::NO_WAIT);
  uint8_t packet[2];
  passed &= connections.size() == 1 &&
            recv(connections[0].peer, packet, sizeof(packet), 0) == 1 &&
            packet[0] == 2 && client->GetStatus().packetsSent == 1;
  client.reset();
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

static int RunReceiveRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  std::vector<uint8_t> received;
  int callbacks = 0;
  auto client = BluetoothLEPacketClient::Create(*loop, [&](auto packet) {
    ++callbacks;
    received.assign(packet.begin(), packet.end());
  });
  BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:01";
  config.psm = 0x81;
  config.maxPacketSize = 4;
  client->Connect(config);
  loop->Run(uv::Loop::Mode::NO_WAIT);
  bool passed = client->GetStatus().connected && connections.size() == 1;
  bool oversized = scenario == "receive-oversize";
  bool finalReply = scenario == "receive-disconnect";
  const uint8_t packet[] = {1, 2, 3, 4, 5, 6};
  send(connections.back().peer, packet, oversized ? 6 : 4, MSG_NOSIGNAL);
  if (finalReply) {
    send(connections.back().peer, packet, 4, MSG_NOSIGNAL);
    shutdown(connections.back().peer, SHUT_WR);
  }
  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }
  auto status = client->GetStatus();
  if (oversized) {
    passed &= callbacks == 0 && status.packetsReceived == 0 &&
              !status.connected && !status.error.empty();
  } else {
    passed &= callbacks == (finalReply ? 2 : 1) &&
              status.packetsReceived == (finalReply ? 2u : 1u) &&
              status.connected == !finalReply &&
              received == std::vector<uint8_t>(packet, packet + 4);
  }
  client.reset();
  loop->Run(uv::Loop::Mode::NO_WAIT);
  loop->Walk([](auto& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

static int RunEmptyDisconnectRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  std::vector<BluetoothLEPacketConnectionStatus> statuses;
  auto client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {},
      [&](const auto& status) { statuses.push_back(status); });
  BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:01";
  config.psm = 0x81;
  auto starter = uv::Timer::Create(loop);
  bool passed = true;
  starter->timeout.connect([&] {
    client->Connect(config);
    passed &= client->GetStatus().connected && connections.size() == 1;
    statuses.clear();
    if (scenario == "disconnect-empty-thread") {
      std::thread worker{[&] { client->Disconnect(""); }};
      worker.join();
    } else {
      client->Disconnect("");
    }
    starter->Close();
  });
  starter->Start(uv::Timer::Time{0});
  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }
  auto status = client->GetStatus();
  const uint8_t packet[] = {0x12};
  passed &= !status.connected && !status.connecting && status.status.empty() &&
            status.transport == BluetoothPacketTransport::NONE &&
            !client->Send(packet) && statuses.size() == 1 &&
            statuses.back().status.empty() && !statuses.back().connected;
  uint8_t received[32];
  passed &= recv(connections.back().peer, received, sizeof(received), 0) == 0;
  statuses.clear();
  client.reset();
  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }
  passed &= statuses.empty() && !loop->IsAlive();
  loop->Walk([](auto& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

static int RunRejectedConfigRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  std::vector<uint8_t> received;
  auto client = BluetoothLEPacketClient::Create(*loop, [&](auto packet) {
    received.assign(packet.begin(), packet.end());
  });
  auto timer = uv::Timer::Create(loop);
  bool passed = true;
  const uint8_t packet[] = {0x12, 0x34};
  timer->timeout.connect([&] {
    BluetoothLEPacketClientConfig config;
    config.address = "AA:BB:CC:DD:EE:01";
    config.psm = 0x81;
    client->Connect(config);
    auto reject = [&] {
      passed &= !client->Connect({});
      auto invalid = config;
      invalid.psm = 0;
      passed &= !client->Connect(invalid);
      invalid = config;
      invalid.address = "AA:BB:CC:DD:EE:XY";
      passed &= !client->Connect(invalid);
      invalid = config;
      invalid.preferL2CAP = false;
      invalid.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
      invalid.gattControlCharacteristicUuid = invalid.gattServiceUuid;
      invalid.gattStatusCharacteristicUuid = "invalid";
      passed &= !client->Connect(invalid);
    };
    if (scenario == "invalid-config-thread") {
      std::thread worker{reject};
      worker.join();
    } else {
      reject();
    }
    auto status = client->GetStatus();
    passed &= status.connected && !status.connecting &&
              status.transport == BluetoothPacketTransport::L2CAP &&
              status.targetAddress == config.address && !status.error.empty();
    passed &= client->Send(packet);
    send(connections.back().peer, packet, sizeof(packet), MSG_NOSIGNAL);
    timer->Close();
  });
  timer->Start(uv::Timer::Time{0});
  auto deadline = uv::Timer::Create(loop);
  deadline->timeout.connect([&] { loop->Stop(); });
  deadline->Start(uv::Timer::Time{50});
  loop->Run();
  passed &=
      connections.size() == 1 && client->GetStatus().connected &&
      received == std::vector<uint8_t>(std::begin(packet), std::end(packet));
  uint8_t sent[2];
  passed &= recv(connections.back().peer, sent, sizeof(sent), 0) == 2 &&
            std::equal(std::begin(packet), std::end(packet), sent);
  client.reset();
  loop->Run(uv::Loop::Mode::NO_WAIT);
  loop->Walk([](auto& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

static int RunRequestOrderRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  auto client = BluetoothLEPacketClient::Create(*loop, [](auto) {});
  auto timer = uv::Timer::Create(loop);
  bool cancel = scenario == "overtake-connect-cancel";
  bool disconnect = scenario == "overtake-disconnect";
  timer->timeout.connect([&] {
    BluetoothLEPacketClientConfig config;
    config.address = "AA:BB:CC:DD:EE:01";
    config.psm = 0x81;
    if (disconnect) {
      client->Connect(config);
    }
    // The caller queues its request while the loop is still in this callback.
    std::thread worker{[&] {
      if (disconnect) {
        client->Disconnect("Old disconnect");
      } else {
        client->Connect(config);
      }
    }};
    worker.join();
    if (cancel) {
      client->Disconnect("Cancelled");
    } else {
      config.address = "AA:BB:CC:DD:EE:02";
      client->Connect(config);
    }
    timer->Close();
  });
  timer->Start(uv::Timer::Time{0});
  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }
  auto status = client->GetStatus();
  bool passed;
  if (cancel) {
    passed = connections.empty() && !status.connecting && !status.connected &&
             status.status == "Cancelled";
  } else {
    passed = connections.size() == (disconnect ? 2u : 1u) &&
             connections.back().addressLastByte == 2 && status.connected &&
             status.targetAddress == "AA:BB:CC:DD:EE:02";
    const uint8_t packet[] = {0x12, 0x34};
    passed &= client->Send(packet);
    loop->Run(uv::Loop::Mode::NO_WAIT);
    uint8_t received[2];
    passed &=
        recv(connections.back().peer, received, sizeof(received), 0) == 2 &&
        std::equal(std::begin(packet), std::end(packet), received);
  }
  client.reset();
  loop->Run(uv::Loop::Mode::NO_WAIT);
  loop->Walk([](auto& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

static int RunReconfigureRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  auto client = BluetoothLEPacketClient::Create(*loop, [](auto) {});
  auto timer = uv::Timer::Create(loop);
  bool sameConfig = scenario == "overtake-reconnect-same";
  bool switchDevice = scenario == "overtake-switch-send";
  bool passed = true;
  BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:01";
  config.psm = 0x81;
  const uint8_t packet[] = {1, 2};
  timer->timeout.connect([&] {
    passed &= client->Connect(config) && client->GetStatus().connected;
    // A duplicate with no intervening disconnect keeps the transport.
    passed &= client->Connect(config) && connections.size() == 1;
    if (switchDevice) {
      config.address = "AA:BB:CC:DD:EE:02";
    } else if (!sameConfig) {
      config.psm = 0x83;
      config.maxPacketSize = 1;
    }
    std::thread worker{[&] {
      if (sameConfig) {
        client->Disconnect();
      }
      passed &= client->Connect(config);
      passed &= !client->Send(packet);
    }};
    worker.join();
    // The loop has not processed the worker's request yet.
    passed &= !client->Send(packet, BluetoothPacketSendMode::QUEUED);
    timer->Close();
  });
  timer->Start(uv::Timer::Time{0});
  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }
  auto status = client->GetStatus();
  passed &= connections.size() == 2 && status.connected &&
            status.targetAddress == config.address;
  if (connections.size() == 2) {
    uint8_t received[2];
    passed &=
        recv(connections.front().peer, received, sizeof(received), 0) == 0;
    passed &= connections.back().psm == htole16(config.psm);
    if (config.maxPacketSize == 1) {
      passed &= !client->Send(packet);
    }
    passed &= client->Send(std::span{packet}.first(1));
    loop->Run(uv::Loop::Mode::NO_WAIT);
    passed &= recv(connections.back().peer, received, sizeof(received), 0) == 1;
  }
  client.reset();
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

static int RunTeardownRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  auto client = BluetoothLEPacketClient::Create(*loop, [](auto) {});
  BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:01";
  config.psm = 0x81;
  client->Connect(config);
  loop->Run(uv::Loop::Mode::NO_WAIT);
  bool passed = client->GetStatus().connected && connections.size() == 1;

  if (scenario == "destroy-before-close") {
    client.reset();
    // Stop the loop before its async teardown callback gets a turn.
    loop->SetClosing();
    loop->Walk([](auto& handle) { handle.Close(); });
    loop->Run();
    loop.reset();
  } else if (scenario == "destroy-after-loop") {
    loop->SetClosing();
    loop->Walk([](auto& handle) { handle.Close(); });
    loop->Run();
    loop.reset();
    client.reset();
  } else {
    client.reset();
    for (int i = 0; i < 3; ++i) {
      loop->Run(uv::Loop::Mode::NO_WAIT);
    }
    passed &= !loop->IsAlive();
    int handles = 0;
    loop->Walk([&](auto& handle) {
      ++handles;
      if (!handle.IsClosing()) {
        handle.Close();
      }
    });
    passed &= handles == 0;
    loop->Run();
  }
  if (connections.size() == 1) {
    uint8_t packet[32];
    // The native connection must close even if the loop closes first.
    passed &= recv(connections[0].peer, packet, sizeof(packet), 0) == 0;
  }
  for (auto& connection : connections) {
    close(connection.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

static int RunAttRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  auto pump = [&] {
    for (int i = 0; i < 16; ++i) {
      loop->Run(uv::Loop::Mode::NO_WAIT);
    }
  };
  std::vector<size_t> sizes;
  bool ready = false;
  auto client = BluetoothLEPacketClient::Create(
      *loop, [&](auto data) { sizes.push_back(data.size()); },
      [&](const auto& status) { ready |= status.connected; });
  BluetoothLEPacketClientConfig config;
  config.preferL2CAP = false;
  config.address = "AA:BB:CC:DD:EE:01";
  config.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
  config.gattControlCharacteristicUuid = "00000000-0000-0000-0000-000000000002";
  config.gattStatusCharacteristicUuid = "00000000-0000-0000-0000-000000000003";
  if (scenario == "att-short") {
    config.gattControlCharacteristicUuid =
        "00002a02-0000-1000-8000-00805f9b34fb";
    config.gattStatusCharacteristicUuid =
        "00002a03-0000-1000-8000-00805f9b34fb";
  }
  bool mtuCase = scenario.starts_with("att-mtu-");
  int limit = mtuCase ? std::min(512, std::stoi(scenario.substr(8)) - 3) : 512;
  config.maxPacketSize = mtuCase ? 600 : 20;
  config.minReceivePacketSize = mtuCase ? limit : 92;
  client->Connect(config);
  pump();
  bool bad = scenario == "att-reversed" || scenario == "att-empty-packet" ||
             scenario == "att-duplicate-cccd" || scenario == "att-descriptor" ||
             scenario == "att-properties" || scenario == "att-write" ||
             scenario == "att-handles" || scenario == "att-crossed" ||
             scenario == "att-early-shrink";
  bool passed = sizes.empty() && client->GetStatus().connected != bad &&
                !client->GetStatus().connecting;
  if (scenario == "att-early-shrink") {
    passed &= !ready && !client->GetStatus().error.empty();
  }
  int peer = connections.front().peer;
  if (!bad && passed) {
    uint8_t data[520];
    while (recv(peer, data, sizeof(data), 0) > 0) {
    }
    auto inject = [&](std::vector<uint8_t> pdu) {
      send(peer, pdu.data(), pdu.size(), MSG_NOSIGNAL);
      pump();
    };

    send(peer, "\x1d\0\0", 3, MSG_NOSIGNAL);
    blockSend = true;
    pump();
    passed &= recv(peer, data, sizeof(data), 0) == 1 && data[0] == 0x1e;
    inject({0x52, 2, 0, 1});
    inject({0xd2, 2, 0, 1});
    inject({0x0a, 1, 0});
    passed &= recv(peer, data, sizeof(data), 0) == 5 && data[0] == 1 &&
              data[1] == 10 && data[4] == 6;
    inject({0x9b, 5, 0, 1});
    inject({0x23, 5, 0, 1, 0, 4, 5, 0, 3, 0, 1});
    inject({0x23, 5, 0, 1, 0, 4, 5, 0, 2, 0, 1, 2});
    for (int n : {limit, limit + 1, limit + 3}) {
      std::vector<uint8_t> value(n + 3);
      value[0] = 0x1b;
      value[1] = 5;
      inject(value);
    }
    passed &=
        sizes == std::vector<size_t>{1, 1, 2, static_cast<size_t>(limit)} &&
        client->GetStatus().packetsSent == 0;
    if (mtuCase) {
      std::vector<uint8_t> packet(limit);
      passed &= client->Send(packet);
      pump();
      passed &= recv(peer, data, sizeof(data), 0) == limit + 3;
      packet.push_back(0);
      passed &= !client->Send(packet) && client->GetStatus().connected;
    }
    if (scenario == "att-shrink") {
      inject({2, 23, 0});
      passed &= !client->GetStatus().connected &&
                recv(peer, data, sizeof(data), 0) == 3 && data[0] == 3;
    }
    if (scenario == "att-changed") {
      inject({0x1d, 12, 0, 20, 0, 30, 0});
      passed &= client->GetStatus().connected &&
                recv(peer, data, sizeof(data), 0) == 1 && data[0] == 0x1e;
      inject({0x1d, 12, 0, 1, 0, 6, 0});
      passed &= !client->GetStatus().connected &&
                recv(peer, data, sizeof(data), 0) == 1 && data[0] == 0x1e;
    }
  }
  client.reset();
  pump();
  loop->Run();
  close(peer);
  return passed ? 0 : 1;
}

static int RunPsmRegression() {
  using namespace wpi::net;
  auto loop = uv::Loop::Create();
  auto pump = [&] {
    for (int i = 0; i < 32; ++i) {
      loop->Run(uv::Loop::Mode::NO_WAIT);
    }
  };
  auto pumpUntil = [&](auto predicate) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
    while (!predicate()) {
      if (std::chrono::steady_clock::now() >= deadline) {
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
      pump();
    }
    return true;
  };
  int received = 0;
  bool ready = false;
  std::shared_ptr<BluetoothLEPacketClient> client;
  client = BluetoothLEPacketClient::Create(
      *loop, [&](auto) { ++received; },
      [&](const auto& status) {
        ready |= status.connected;
        if ((scenario == "psm-cancel-read" &&
             status.status == "Reading Bluetooth SPSM") ||
            (scenario == "psm-cancel-open" &&
             status.status == "Opening discovered Bluetooth L2CAP channel")) {
          client->Disconnect();
        }
      });
  BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:01";
  config.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
  config.gattControlCharacteristicUuid = "00000000-0000-0000-0000-000000000002";
  config.gattStatusCharacteristicUuid = "00000000-0000-0000-0000-000000000003";
  if (scenario == "psm-sdu") {
    config.maxPacketSize = 600;
  }
  config.gattPsmCharacteristicUuid = "00000000-0000-0000-0000-000000000004";
  config.minReceivePacketSize = 92;
  bool passed = true;
  for (uint8_t psm : {129, 130, 130, 255}) {
    published = psm;
    operations.clear();
    passed &= client->Connect(config);
    pump();
    if (scenario.starts_with("psm-bond")) {
      passed &= pumpUntil([&] { return !client->GetStatus().connecting; });
      passed &= upgrades == 1;
    }
    if (scenario == "psm-retry") {
      passed &= pumpUntil([&] { return !client->GetStatus().connecting; });
      passed &= connections.size() == 3;
    }
    auto status = client->GetStatus();
    bool channel = scenario == "psm-sdu" || scenario == "psm-bond" ||
                   scenario == "psm-retry" || scenario == "psm-retained" ||
                   scenario == "psm-fresh" || scenario == "psm-small" ||
                   scenario == "psm-inline" || scenario == "psm-empty-gatt";
    bool failed = scenario == "psm-changed" || scenario == "psm-out-of-sync" ||
                  scenario == "psm-bond-refused" || scenario == "psm-lost" ||
                  scenario == "psm-capacity" || scenario == "psm-security" ||
                  scenario == "psm-early-shrink" ||
                  scenario.starts_with("psm-cancel");
    bool unread = scenario == "psm-early-shrink" || scenario == "psm-absent" ||
                  scenario == "psm-duplicate" || scenario == "psm-unreadable" ||
                  scenario == "psm-cancel-read";
    std::vector<int> expected;
    if (scenario.starts_with("psm-bond")) {
      expected.push_back(-1);
    }
    if (!unread) {
      expected.push_back(-1);
    }
    if (channel || scenario == "psm-lost" || scenario == "psm-refused" ||
        scenario == "psm-async") {
      expected.push_back(psm);
    }
    if ((!channel && !failed) || scenario == "psm-early-shrink") {
      expected.push_back(-2);
    }
    if (scenario == "psm-early-shrink") {
      passed &= !ready && !status.error.empty();
    }
    passed &= validEndpoint && operations == expected &&
              status.connected != failed && !status.connecting;
    passed &= status.transport == (failed    ? BluetoothPacketTransport::NONE
                                   : channel ? BluetoothPacketTransport::L2CAP
                                             : BluetoothPacketTransport::GATT);
    if (channel && passed) {
      auto invalid = config;
      invalid.psm = 256;
      invalid.gattPsmCharacteristicUuid.clear();
      passed &= !client->Connect(invalid);
      invalid = config;
      invalid.psm = 129;
      passed &= !client->Connect(invalid);
      invalid = config;
      invalid.gattPsmCharacteristicUuid[0] = '+';
      passed &= !client->Connect(invalid);
      invalid.gattPsmCharacteristicUuid = "123";
      passed &= !client->Connect(invalid) && client->GetStatus().connected;
      auto& att = connections[connections.size() - 2];
      uint8_t discard[128];
      while (recv(att.peer, discard, sizeof(discard), 0) > 0) {
      }
      const uint8_t indication[] = {0x1d, 1, 0};
      send(att.peer, indication, sizeof(indication), MSG_NOSIGNAL);
      send(connections.back().peer, indication, sizeof(indication),
           MSG_NOSIGNAL);
      pump();
      passed &= recv(att.peer, discard, sizeof(discard), 0) == 1 &&
                discard[0] == 0x1e && received == 1;
      received = 0;
      if (scenario == "psm-sdu") {
        uint8_t packet[600] = {};
        send(connections.back().peer, packet, sizeof(packet), MSG_NOSIGNAL);
        pump();
        passed &= received == 1 && client->Send(packet);
        pump();
        passed &=
            recv(connections.back().peer, packet, sizeof(packet), 0) == 600;
      }
      if (scenario == "psm-bond") {
        encrypted = false;
        send(connections.back().peer, indication, sizeof(indication),
             MSG_NOSIGNAL);
        pump();
        passed &= received == 0 && !client->GetStatus().connected;
        // The next session must encrypt before discovery, even if the
        // peripheral now accepts an unprotected metadata read.
        operations.clear();
        passed &= client->Connect(config);
        passed &= pumpUntil([&] { return client->GetStatus().connected; });
        passed &= client->GetStatus().connected && upgrades == 2 &&
                  operations == std::vector<int>{-1, psm};
        client->Disconnect();
        pump();
        break;
      }
      shutdown(att.peer, SHUT_RDWR);
      pump();
      passed &= !client->GetStatus().connected;
    }
    client->Disconnect();
    pump();
    if (!passed || scenario != "psm-fresh") {
      break;
    }
  }
  client.reset();
  pump();
  loop->Run();
  for (auto& c : connections) {
    close(c.peer);
  }
  wpi::util::println("{}: passed={:d}", scenario, passed);
  return passed ? 0 : 1;
}

int main(int argc, char** argv) {
  using namespace wpi::net;
  scenario = argc > 1 ? argv[1] : "cancel-l2cap";
  if (scenario.starts_with("psm-")) {
    return RunPsmRegression();
  }
  if (scenario.starts_with("att-")) {
    return RunAttRegression();
  }
  if (scenario.starts_with("receive-")) {
    return RunReceiveRegression();
  }
  if (scenario.starts_with("disconnect-")) {
    return RunEmptyDisconnectRegression();
  }
  if (scenario.starts_with("invalid-")) {
    return RunRejectedConfigRegression();
  }
  if (scenario == "overtake-switch-send" ||
      scenario == "overtake-reconfigure" ||
      scenario == "overtake-reconnect-same") {
    return RunReconfigureRegression();
  }
  if (scenario.starts_with("overtake-")) {
    return RunRequestOrderRegression();
  }
  if (scenario == "send-expired") {
    return RunExpiredSendRegression();
  }
  if (scenario.starts_with("send-")) {
    return RunSendRegression();
  }
  if (scenario.starts_with("destroy-")) {
    return RunTeardownRegression();
  }
  bool replace = scenario.starts_with("replace-");
  std::string stage = scenario.substr(scenario.find('-') + 1);
  std::string trigger;
  if (stage == "l2cap") {
    trigger = "Connecting (L2CAP)";
  } else if (stage == "gatt") {
    trigger = "Connecting (GATT)";
  } else if (stage == "fallback") {
    trigger = "L2CAP unavailable; connecting GATT";
  } else if (stage == "mtu") {
    trigger = "Negotiating Bluetooth GATT MTU";
  } else if (stage == "service") {
    trigger = "Discovering Bluetooth GATT service";
  } else if (stage == "characteristics") {
    trigger = "Discovering Bluetooth GATT characteristics";
  } else if (stage == "descriptor") {
    trigger = "Discovering Bluetooth GATT notification descriptor";
  } else if (stage == "notifications") {
    trigger = "Enabling Bluetooth GATT notifications";
  } else if (stage == "error") {
    trigger = "Malformed Bluetooth GATT MTU response";
  } else {
    return 2;
  }

  auto loop = uv::Loop::Create();
  bool acted = false;
  bool lateStatus = false;
  std::shared_ptr<BluetoothLEPacketClient> client;
  client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {},
      [&](const auto& status) {
        if (acted) {
          lateStatus |= replace ? status.targetAddress != "AA:BB:CC:DD:EE:02"
                                : status.status != "Cancelled";
          return;
        }
        if (status.status != trigger) {
          return;
        }
        acted = true;
        if (replace) {
          BluetoothLEPacketClientConfig next;
          next.address = "AA:BB:CC:DD:EE:02";
          next.psm = 0x81;
          client->Connect(next);
        } else {
          client->Disconnect("Cancelled");
        }
      });
  BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:01";
  config.psm = 0x81;
  config.preferL2CAP = stage == "l2cap" || stage == "fallback";
  config.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
  config.gattControlCharacteristicUuid = "00000000-0000-0000-0000-000000000002";
  config.gattStatusCharacteristicUuid = "00000000-0000-0000-0000-000000000003";
  client->Connect(config);

  auto timer = uv::Timer::Create(loop);
  timer->timeout.connect([&] { loop->Stop(); });
  timer->Start(uv::Timer::Time{50});
  loop->Run();
  auto status = client->GetStatus();
  bool passed = acted && !lateStatus && !status.connecting &&
                connections.size() == (replace ? 2u : 1u);
  if (replace) {
    uint8_t packet[32];
    errno = 0;
    auto received = recv(connections.back().peer, packet, sizeof(packet), 0);
    passed &= status.connected &&
              status.transport == BluetoothPacketTransport::L2CAP &&
              received < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
  } else {
    passed &= !status.connected && status.status == "Cancelled";
  }
  wpi::util::println(
      "{}: acted={:d} late_status={:d} connections={} passed={:d}", scenario,
      acted, lateStatus, connections.size(), passed);
  client.reset();
  loop->Run(uv::Loop::Mode::NO_WAIT);
  loop->Walk([](auto& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();
  for (auto& connection : connections) {
    close(connection.peer);
  }
  return passed ? 0 : 1;
}
