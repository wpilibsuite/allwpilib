// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <arpa/inet.h>
#include <dlfcn.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "wpi/net/BluetoothLEPacketClient.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Poll.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/print.hpp"

// Use loopback TCP sockets to inject immediate connect errors and asynchronous
// SO_ERROR failures without a Bluetooth radio.
static sockaddr_in refusedAddress;
static int reserved;
static int attempts;
static std::string scenario;
static int gattAttempts;
static std::chrono::steady_clock::time_point firstGatt;
static int64_t retryMs = -1;
static std::string transports;
struct BluetoothAddress {
  sa_family_t family;
  uint16_t psm;
  uint8_t address[6];
  uint16_t cid;
  uint8_t type;
};
extern "C" int getsockopt(int fd, int level, int opt, void* value,
                          socklen_t* size) {
  auto real = reinterpret_cast<int (*)(int, int, int, void*, socklen_t*)>(
      dlsym(RTLD_NEXT, "getsockopt"));
  int result = real(fd, level, opt, value, size);
  if (result == 0 && level == SOL_SOCKET && opt == SO_ERROR &&
      (*static_cast<int*>(value) == ECONNREFUSED ||
       (scenario == "link-discovery" &&
        *static_cast<int*>(value) == ECONNRESET)) &&
      scenario.starts_with("link-") &&
      !(scenario == "link-first-only" && attempts == 2) &&
      !(scenario == "link-second-only" && attempts == 1)) {
    *static_cast<int*>(value) = ENOSYS;
  }
  return result;
}
extern "C" int socket(int domain, int type, int protocol) {
  auto real =
      reinterpret_cast<int (*)(int, int, int)>(dlsym(RTLD_NEXT, "socket"));
  return domain == AF_BLUETOOTH ? real(AF_INET, SOCK_STREAM, 0)
                                : real(domain, type, protocol);
}
extern "C" int bind(int fd, const sockaddr* addr, socklen_t size) {
  auto real = reinterpret_cast<int (*)(int, const sockaddr*, socklen_t)>(
      dlsym(RTLD_NEXT, "bind"));
  return addr->sa_family == AF_BLUETOOTH ? 0 : real(fd, addr, size);
}
extern "C" int connect(int fd, const sockaddr* addr, socklen_t size) {
  auto real = reinterpret_cast<int (*)(int, const sockaddr*, socklen_t)>(
      dlsym(RTLD_NEXT, "connect"));
  if (addr->sa_family == AF_BLUETOOTH) {
    ++attempts;
    bool gatt = reinterpret_cast<const BluetoothAddress*>(addr)->cid == 4;
    transports += gatt ? 'G' : 'L';
    if (scenario.starts_with("link-")) {
      if (attempts == 2) {
        firstGatt = std::chrono::steady_clock::now();
        if (scenario == "link-discovery") {
          listen(reserved, 1);
        }
      } else if (attempts == 3) {
        retryMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - firstGatt)
                      .count();
        if (scenario == "link-recover") {
          listen(reserved, 1);
        }
      }
      if (scenario == "link-immediate") {
        errno = ENOSYS;
        return -1;
      }
    } else if (gatt) {
      ++gattAttempts;
      if (gattAttempts == 1) {
        firstGatt = std::chrono::steady_clock::now();
      } else {
        retryMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - firstGatt)
                      .count();
      }
      if (scenario == "fatal") {
        errno = EACCES;
        return -1;
      }
      if (gattAttempts == 1 || scenario == "persistent") {
        errno = ENOMEM;
        return -1;
      }
    }
    return real(fd, reinterpret_cast<sockaddr*>(&refusedAddress),
                sizeof(refusedAddress));
  }
  return real(fd, addr, size);
}
extern "C" int setsockopt(int fd, int level, int opt, const void* value,
                          socklen_t size) {
  auto real = reinterpret_cast<int (*)(int, int, int, const void*, socklen_t)>(
      dlsym(RTLD_NEXT, "setsockopt"));
  return level == 274 ? 0 : real(fd, level, opt, value, size);
}
int main(int argc, char** argv) {
  std::string mode = argc > 1 ? argv[1] : "fallback";
  scenario = mode;
  bool link = mode.starts_with("link-");
  bool established = mode == "established";
  // Reserve an unused port without listening, guaranteeing ECONNREFUSED.
  reserved = socket(AF_INET, SOCK_STREAM, 0);
  refusedAddress.sin_family = AF_INET;
  refusedAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(reserved, reinterpret_cast<sockaddr*>(&refusedAddress),
           sizeof(refusedAddress))) {
    return 2;
  }
  socklen_t size = sizeof(refusedAddress);
  if (getsockname(reserved, reinterpret_cast<sockaddr*>(&refusedAddress),
                  &size)) {
    return 2;
  }
  if (established && listen(reserved, 1)) {
    return 2;
  }
  auto loop = wpi::net::uv::Loop::Create();
  bool deadline = false;
  std::vector<std::string> errors;
  bool connectedSeen = false;
  bool retrySeen = false;
  bool discoverySeen = false;
  bool replaced = false;
  bool staleSafe = true;
  std::shared_ptr<wpi::net::uv::Poll> oldPoll;
  std::shared_ptr<wpi::net::BluetoothLEPacketClient> client;
  auto resetPeer = [] {
    int peer = accept(reserved, nullptr, nullptr);
    linger reset{1, 0};
    setsockopt(peer, SOL_SOCKET, SO_LINGER, &reset, sizeof(reset));
    close(peer);
  };
  client = wpi::net::BluetoothLEPacketClient::Create(
      *loop, [](auto) {},
      [&](const auto& status) {
        if (status.status == (link ? "Retrying Bluetooth connection"
                                   : "Retrying Bluetooth GATT connection")) {
          staleSafe &= status.connecting && !status.connected &&
                       status.error.empty() && !retrySeen;
          retrySeen = true;
          if (mode.ends_with("cancel") || mode.ends_with("replace")) {
            // Let any stale retry fire, even if reaching this point was slow.
            wpi::net::uv::Timer::SingleShot(
                loop, wpi::net::uv::Timer::Time{1000}, [&] { loop->Stop(); });
          }
          if (mode == "cancel") {
            client->Disconnect("Cancelled during retry");
          }
          if (mode == "link-cancel") {
            wpi::net::uv::Timer::SingleShot(
                loop, wpi::net::uv::Timer::Time{10},
                [&] { client->Disconnect("Cancelled during retry"); });
          }
          if (mode.ends_with("replace") && !replaced) {
            replaced = true;
            wpi::net::BluetoothLEPacketClientConfig next;
            next.address = "AA:BB:CC:DD:EE:00";
            next.preferL2CAP = false;
            next.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
            next.gattControlCharacteristicUuid =
                "00000000-0000-0000-0000-000000000002";
            next.gattStatusCharacteristicUuid =
                "00000000-0000-0000-0000-000000000003";
            client->Connect(next);
          }
        }
        if (status.status == "Connecting (L2CAP)") {
          loop->Walk([&](auto& h) {
            if (auto p = dynamic_cast<wpi::net::uv::Poll*>(&h)) {
              oldPoll = p->shared_from_this();
            }
          });
        }
        if (status.status == "Connecting (GATT)" && oldPoll) {
          oldPoll->error(wpi::net::uv::Error{UV_EBADF});
          staleSafe &= client->GetStatus().connecting;
          oldPoll->pollEvent(UV_READABLE | UV_WRITABLE | UV_DISCONNECT);
          staleSafe &= client->GetStatus().connecting;
        }
        if (mode == "link-discovery" &&
            status.status == "Negotiating Bluetooth GATT MTU") {
          // Let the ATT request go out before injecting a second ENOSYS.
          discoverySeen = true;
          wpi::net::uv::Timer::SingleShot(loop, wpi::net::uv::Timer::Time{10},
                                          resetPeer);
        }
        if (status.connected) {
          connectedSeen = true;
          if (mode == "link-recover") {
            loop->Stop();
          }
          if (established) {
            resetPeer();
          }
        }
        if (!status.error.empty()) {
          errors.push_back(status.error);
        }
        if (!mode.ends_with("cancel") && !mode.ends_with("replace") &&
            attempts && !status.connecting && !status.connected &&
            !status.error.empty()) {
          loop->Stop();
        }
      });
  wpi::net::BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:FF";
  config.psm = 0x81;
  config.preferL2CAP = mode == "fallback" || (link && mode != "link-direct");
  config.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
  config.gattControlCharacteristicUuid = "00000000-0000-0000-0000-000000000002";
  config.gattStatusCharacteristicUuid = "00000000-0000-0000-0000-000000000003";
  client->Connect(config);
  auto timer = wpi::net::uv::Timer::Create(loop);
  timer->timeout.connect([&] {
    deadline = true;
    loop->Stop();
  });
  timer->Start(wpi::net::uv::Timer::Time{30000});
  loop->Run();
  auto status = client->GetStatus();
  wpi::util::println(
      "attempts={} deadline={:d} connecting={:d} connected={:d} error={}",
      attempts, deadline, status.connecting, status.connected, status.error);
  bool passed =
      !status.connecting && !status.connected && staleSafe && !connectedSeen;
  if (mode.ends_with("cancel")) {
    passed &= !deadline && transports == (link ? "LG" : "G") && retrySeen &&
              status.status == "Cancelled during retry";
  } else if (mode.ends_with("replace")) {
    passed &=
        !deadline && transports == (link ? "LGG" : "GG") && retrySeen &&
        status.targetAddress == "AA:BB:CC:DD:EE:00" &&
        status.error.find(link ? "Function not implemented"
                               : "Connection refused") != std::string::npos;
  } else if (mode == "link-discovery") {
    passed &=
        !deadline && discoverySeen && !retrySeen && transports == "LG" &&
        status.error.find("Function not implemented") != std::string::npos;
  } else if (mode == "link-direct" || mode == "link-first-only" ||
             mode == "link-second-only") {
    passed &= !deadline && !retrySeen &&
              transports == (mode == "link-direct" ? "G" : "LG") &&
              status.error.find(mode == "link-first-only"
                                    ? "Connection refused"
                                    : "Function not implemented") !=
                  std::string::npos;
  } else if (link) {
    if (mode == "link-recover") {
      passed = staleSafe && !status.connecting && connectedSeen &&
               status.connected && status.error.empty() && transports == "LGL";
    } else {
      passed &=
          transports == "LGLG" &&
          status.error.find("Function not implemented") != std::string::npos;
    }
    passed &= !deadline && retrySeen && retryMs >= 450;
  } else {
    std::string expected = mode == "persistent" ? "Cannot allocate memory"
                           : mode == "fatal"    ? "Permission denied"
                                                : "Connection refused";
    passed &= !deadline &&
              attempts == (mode == "fallback" ? 3
                           : mode == "fatal"  ? 1
                                              : 2) &&
              retrySeen == (mode != "fatal") &&
              status.error.find(expected) != std::string::npos;
    if (mode != "fatal") {
      passed &= retryMs >= 200;
    }
  }
  wpi::util::println(
      "mode={} transports={} retry_ms={} "
      "retry_seen={:d} stale_safe={:d} "
      "passed={:d}",
      mode, transports, retryMs, retrySeen, staleSafe, passed);
  oldPoll.reset();
  client.reset();
  loop->Run(wpi::net::uv::Loop::Mode::NO_WAIT);
  loop->Walk([](wpi::net::uv::Handle& h) {
    if (!h.IsClosing()) {
      h.Close();
    }
  });
  loop->Run();
  close(reserved);
  return passed ? 0 : 1;
}
