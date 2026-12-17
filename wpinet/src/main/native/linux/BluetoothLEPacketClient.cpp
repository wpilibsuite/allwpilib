// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/BluetoothLEPacketClient.hpp"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../cpp/BluetoothAddress.hpp"
#include "BlueZInternal.hpp"
#include "wpi/net/uv/Async.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Poll.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/Endian.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/print.hpp"
#include "wpi/util/scope"

namespace uv = wpi::net::uv;

using namespace wpi::net;

namespace {

// These constants and structs mirror the Linux Bluetooth socket ABI so the
// packet transport can be built without the BlueZ development headers.
#ifndef AF_BLUETOOTH
constexpr int WPI_AF_BLUETOOTH = 31;
#else
constexpr int WPI_AF_BLUETOOTH = AF_BLUETOOTH;
#endif
constexpr int BLUETOOTH_PROTOCOL_L2CAP = 0;
constexpr int WPI_SOL_BLUETOOTH = 274;
constexpr int WPI_BT_SECURITY = 4;
constexpr uint8_t WPI_BT_SECURITY_LOW = 1;
constexpr uint8_t WPI_BT_SECURITY_MEDIUM = 2;
constexpr uint8_t WPI_BDADDR_LE_PUBLIC = 0x01;
constexpr uint8_t WPI_BDADDR_LE_RANDOM = 0x02;
constexpr uint16_t WPI_L2CAP_CID_ATT = 0x0004;

constexpr uint16_t DEFAULT_ATT_MTU = 23;
constexpr uint16_t MAX_ATT_MTU = 517;
constexpr uint8_t ATT_OP_ERROR_RESPONSE = 0x01;
constexpr uint8_t ATT_OP_EXCHANGE_MTU_REQUEST = 0x02;
constexpr uint8_t ATT_OP_EXCHANGE_MTU_RESPONSE = 0x03;
constexpr uint8_t ATT_OP_FIND_INFORMATION_REQUEST = 0x04;
constexpr uint8_t ATT_OP_FIND_INFORMATION_RESPONSE = 0x05;
constexpr uint8_t ATT_OP_FIND_BY_TYPE_VALUE_REQUEST = 0x06;
constexpr uint8_t ATT_OP_FIND_BY_TYPE_VALUE_RESPONSE = 0x07;
constexpr uint8_t ATT_OP_READ_BY_TYPE_REQUEST = 0x08;
constexpr uint8_t ATT_OP_READ_BY_TYPE_RESPONSE = 0x09;
constexpr uint8_t ATT_OP_WRITE_REQUEST = 0x12;
constexpr uint8_t ATT_OP_WRITE_RESPONSE = 0x13;
constexpr uint8_t ATT_OP_NOTIFICATION = 0x1b;
constexpr uint8_t ATT_OP_WRITE_COMMAND = 0x52;
constexpr uint8_t ATT_ERROR_ATTRIBUTE_NOT_FOUND = 0x0a;

constexpr uint16_t GATT_PRIMARY_SERVICE_UUID = 0x2800;
constexpr uint16_t GATT_CHARACTERISTIC_UUID = 0x2803;
constexpr uint16_t GATT_CLIENT_CHARACTERISTIC_CONFIG_UUID = 0x2902;
constexpr uv::Timer::Time BLUETOOTH_CONNECT_TIMEOUT{8000};
constexpr uv::Timer::Time GATT_SOCKET_RETRY_DELAY{250};
constexpr uv::Timer::Time LINK_RETRY_DELAY{500};

#ifndef MSG_NOSIGNAL
constexpr int MSG_NOSIGNAL = 0;
#endif

struct bdaddr_t {
  uint8_t b[6];
} __attribute__((packed));

struct sockaddr_l2 {
  sa_family_t l2_family;
  uint16_t l2_psm;
  bdaddr_t l2_bdaddr;
  uint16_t l2_cid;
  uint8_t l2_bdaddr_type;
};

struct bt_security {
  uint8_t level;
  uint8_t key_size;
};

uint16_t HostToLe16(uint16_t value) {
  return wpi::util::support::endian::byte_swap(value, std::endian::little);
}

bdaddr_t ToBlueZAddress(uint64_t address) {
  // The Linux socket ABI stores the least significant octet first.
  bdaddr_t result{};
  for (auto& octet : result.b) {
    octet = static_cast<uint8_t>(address);
    address >>= 8;
  }
  return result;
}

bool ParseUuid128(std::string_view uuid, std::array<uint8_t, 16>* out) {
  if (uuid.size() != 36) {
    return false;
  }

  // UUID text groups the hex digits as 8-4-4-4-12, most significant first.
  std::array<uint8_t, 16> bigEndian{};
  size_t pos = 0;
  for (auto& octet : bigEndian) {
    if (pos == 8 || pos == 13 || pos == 18 || pos == 23) {
      if (uuid[pos] != '-') {
        return false;
      }
      ++pos;
    }

    auto byte = wpi::util::parse_integer<uint8_t>(uuid.substr(pos, 2), 16);
    if (!byte) {
      return false;
    }
    octet = *byte;
    pos += 2;
  }

  // ATT carries the UUID least significant octet first.
  std::reverse_copy(bigEndian.begin(), bigEndian.end(), out->begin());
  return true;
}

int SetCloseOnExecAndNonBlock(int fd) {
  int flags = fcntl(fd, F_GETFD, 0);
  if (flags < 0 || fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0) {
    return -1;
  }

  flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    return -1;
  }

  return 0;
}

std::string ErrnoString(std::string_view prefix) {
  return std::format("{}: {}", prefix, std::strerror(errno));
}

ssize_t ReceivePacket(int fd, std::span<uint8_t> packet) {
  iovec buffer{packet.data(), packet.size()};
  msghdr message{};
  message.msg_iov = &buffer;
  message.msg_iovlen = 1;
  // The analyzer mistakes std::weak_ptr::lock() in the poll callback for
  // a mutex lock. The socket is also non-blocking.
  // NOLINTNEXTLINE(clang-analyzer-unix.BlockInCriticalSection)
  ssize_t received = ::recvmsg(fd, &message, 0);
  if (received >= 0 && (message.msg_flags & MSG_TRUNC) != 0) {
    // A packet socket discards the remainder; never deliver a partial packet.
    errno = EMSGSIZE;
    return -1;
  }
  return received;
}

void AppendLe16(std::vector<uint8_t>* data, uint16_t value) {
  size_t offset = data->size();
  data->resize(offset + sizeof(value));
  wpi::util::support::endian::write16le(data->data() + offset, value);
}

void AppendUuid16(std::vector<uint8_t>* data, uint16_t uuid) {
  AppendLe16(data, uuid);
}

struct GattUuids {
  std::array<uint8_t, 16> service;
  std::array<uint8_t, 16> control;
  std::array<uint8_t, 16> status;
};

std::optional<GattUuids> ParseGattUuids(
    const BluetoothLEPacketClientConfig& config) {
  GattUuids uuids;
  if (ParseUuid128(config.gattServiceUuid, &uuids.service) &&
      ParseUuid128(config.gattControlCharacteristicUuid, &uuids.control) &&
      ParseUuid128(config.gattStatusCharacteristicUuid, &uuids.status)) {
    return uuids;
  }
  return std::nullopt;
}

bool Uuid128Equals(std::span<const uint8_t> value,
                   const std::array<uint8_t, 16>& uuid) {
  return value.size() == uuid.size() &&
         std::equal(value.begin(), value.end(), uuid.begin());
}

enum class SocketRetry { GATT_ENOMEM, LINK_ENOSYS };

enum class GattDiscoveryState {
  IDLE,
  WAIT_MTU_RESPONSE,
  WAIT_SERVICE_RESPONSE,
  WAIT_CHARACTERISTIC_RESPONSE,
  WAIT_DESCRIPTOR_RESPONSE,
  WAIT_CCCD_WRITE_RESPONSE,
  CONNECTED
};

std::string_view TransportName(BluetoothPacketTransport transport) {
  switch (transport) {
    case BluetoothPacketTransport::NONE:
      return "none";
    case BluetoothPacketTransport::L2CAP:
      return "L2CAP";
    case BluetoothPacketTransport::GATT:
      return "GATT";
  }
  return "unknown";
}

std::string_view GattStateName(GattDiscoveryState state) {
  switch (state) {
    case GattDiscoveryState::IDLE:
      return "idle";
    case GattDiscoveryState::WAIT_MTU_RESPONSE:
      return "wait_mtu";
    case GattDiscoveryState::WAIT_SERVICE_RESPONSE:
      return "wait_service";
    case GattDiscoveryState::WAIT_CHARACTERISTIC_RESPONSE:
      return "wait_characteristics";
    case GattDiscoveryState::WAIT_DESCRIPTOR_RESPONSE:
      return "wait_descriptor";
    case GattDiscoveryState::WAIT_CCCD_WRITE_RESPONSE:
      return "wait_cccd";
    case GattDiscoveryState::CONNECTED:
      return "connected";
  }
  return "unknown";
}

struct GattCharacteristicInfo {
  uint16_t declarationHandle = 0;
  uint16_t valueHandle = 0;
  bool hasUuid128 = false;
  std::array<uint8_t, 16> uuid128{};
};

}  // namespace

class BluetoothLEPacketClient::Impl
    : public std::enable_shared_from_this<BluetoothLEPacketClient::Impl> {
 public:
  using LoopFunc = std::function<void()>;
  using UvExecFunc = uv::Async<LoopFunc>;

  static std::shared_ptr<Impl> Create(uv::Loop& loop,
                                      PacketCallback packetCallback,
                                      StatusCallback statusCallback) {
    auto impl = std::make_shared<Impl>(loop, std::move(packetCallback),
                                       std::move(statusCallback));
    impl->m_exec = UvExecFunc::Create(loop);
    if (!impl->m_exec) {
      return nullptr;
    }
    impl->m_exec->wakeup.connect([](auto func) { func(); });
    return impl;
  }

  Impl(uv::Loop& loop, PacketCallback packetCallback,
       StatusCallback statusCallback)
      : m_loop{loop},
        m_packetCallback{std::move(packetCallback)},
        m_statusCallback{std::move(statusCallback)} {
    m_status.supported = true;
    m_status.status = "Waiting for Bluetooth address";
  }

  ~Impl() {
    ResetConnectionOnLoop();
    if (m_connectTimer) {
      m_connectTimer->Close();
    }
    if (m_exec && !m_exec->IsClosing()) {
      // The callback handle retains itself until closed on its owning loop.
      auto exec = std::move(m_exec);
      exec->Send([exec] { exec->Close(); });
    }
  }

  bool Connect(BluetoothLEPacketClientConfig config) {
    Trace("connect requested address={} type={} psm=0x{:04x} prefer_l2cap={}",
          config.address,
          config.addressType == BluetoothAddressType::PUBLIC ? "public"
                                                             : "random",
          config.psm, config.preferL2CAP);
    if (config.address.empty()) {
      SetRequestError("No Bluetooth address configured");
      return false;
    }
    if (config.preferL2CAP && config.psm == 0) {
      SetRequestError("No Bluetooth L2CAP PSM configured");
      return false;
    }

    auto address = detail::ParseBluetoothAddress(config.address);
    if (!address) {
      SetRequestError("Bluetooth address must use the form AA:BB:CC:DD:EE:FF");
      return false;
    }
    auto uuids = ParseGattUuids(config);
    if (!config.preferL2CAP && !uuids) {
      SetRequestError("Bluetooth GATT UUIDs must use 128-bit UUID string form");
      return false;
    }

    uint64_t request;
    {
      std::scoped_lock lock{m_statusMutex};
      if (m_activeRequest == m_requestGeneration &&
          (m_status.connecting || m_status.connected) && config == m_config) {
        return true;
      }
      request = ++m_requestGeneration;
    }
    auto self = shared_from_this();
    m_exec->Send([self, config = std::move(config),
                  remoteAddress = ToBlueZAddress(*address), uuids, request] {
      if (request == self->m_requestGeneration) {
        self->ConnectOnLoop(config, remoteAddress, uuids, request);
      }
    });
    return true;
  }

  void Disconnect(std::string_view reason) {
    Trace("disconnect requested reason={}", reason);
    uint64_t request = ++m_requestGeneration;
    auto self = shared_from_this();
    std::string reasonString{reason};
    m_exec->Send([self, reasonString = std::move(reasonString), request] {
      if (request == self->m_requestGeneration) {
        self->CloseOnLoop(reasonString);
      }
    });
  }

  // Destruction closes the transport without publishing a user callback.
  void Shutdown() {
    m_shuttingDown = true;
    ++m_requestGeneration;
    auto self = shared_from_this();
    m_exec->Send([self] { self->ResetConnectionOnLoop(); });
  }

  bool Send(std::span<const uint8_t> packet, BluetoothPacketSendMode mode,
            std::chrono::steady_clock::time_point deadline =
                std::chrono::steady_clock::time_point::max()) {
    if (packet.empty() || std::chrono::steady_clock::now() >= deadline) {
      return false;
    }

    bool tooLarge = false;
    uint64_t generation = 0;
    {
      std::scoped_lock lock{m_statusMutex};
      if (!m_status.connected || m_activeRequest != m_requestGeneration) {
        return false;
      }
      tooLarge = packet.size() > m_config.maxPacketSize;
      if (!tooLarge) {
        if (m_sendPending) {
          return false;
        }
        m_sendPending = true;
        generation = m_sendGeneration;
      }
    }
    if (tooLarge) {
      UpdateStatus([](auto& status) {
        status.error = "Packet is larger than Bluetooth transport MTU";
      });
      return false;
    }

    auto self = shared_from_this();
    if (m_loop.GetThreadId() == std::this_thread::get_id()) {
      return SendOnLoop(packet, mode, generation, deadline);
    }
    std::vector<uint8_t> packetCopy{packet.begin(), packet.end()};
    m_exec->Send(
        [self, packetCopy = std::move(packetCopy), mode, generation, deadline] {
          self->SendOnLoop(packetCopy, mode, generation, deadline);
        });
    return true;
  }

  BluetoothLEPacketConnectionStatus GetStatus() const {
    std::scoped_lock lock{m_statusMutex};
    return m_status;
  }

 private:
  // Trace() is safe for caller-thread errors too; connection/traffic state is
  // logged only on the event loop. Preserve errno across all diagnostic I/O.
  template <typename... Args>
  void Trace(std::format_string<Args...> fmt, Args&&... args) const {
    if (!m_traceEnabled) {
      return;
    }
    int savedErrno = errno;
    wpi::util::scope_exit restoreErrno{[&] { errno = savedErrno; }};
    auto now = std::chrono::floor<std::chrono::milliseconds>(
        std::chrono::system_clock::now());
    wpi::util::print(stderr, "[BT client={} utc={:%F %T}Z] {}\n",
                     static_cast<const void*>(this), now,
                     std::format(fmt, std::forward<Args>(args)...));
  }

  void TraceConnection(std::string_view event) const {
    if (!m_traceEnabled) {
      return;
    }
    int savedErrno = errno;
    wpi::util::scope_exit restoreErrno{[&] { errno = savedErrno; }};
    auto now = std::chrono::steady_clock::now();
    auto age = [now](auto time) {
      return std::chrono::duration_cast<std::chrono::milliseconds>(now - time)
          .count();
    };
    Trace(
        "{} gen={} fd={} transport={} gatt={} socket_ms={} tx={} rx={} "
        "rx_age_ms={} would_block={} ignored_notifications={} pending_bytes={}",
        event, m_connectGeneration, m_socket, TransportName(m_activeTransport),
        GattStateName(m_gattState), age(m_traceSocketStart), m_traceTxPackets,
        m_traceRxPackets, m_traceRxPackets ? age(m_traceLastRx) : -1,
        m_traceWouldBlock, m_traceIgnoredNotifications, m_pendingPacket.size());
  }

  void TraceSocket(std::string_view event) const {
    if (!m_traceEnabled) {
      return;
    }
    int savedErrno = errno;
    wpi::util::scope_exit restoreErrno{[&] { errno = savedErrno; }};
    TraceConnection(event);
    if (m_socket < 0) {
      return;
    }
    sockaddr_l2 local{};
    sockaddr_l2 peer{};
    socklen_t size = sizeof(local);
    int localError =
        ::getsockname(m_socket, reinterpret_cast<sockaddr*>(&local), &size) < 0
            ? errno
            : 0;
    size = sizeof(peer);
    int peerError =
        ::getpeername(m_socket, reinterpret_cast<sockaddr*>(&peer), &size) < 0
            ? errno
            : 0;
    // Do not query SO_ERROR here: reading it clears the pending socket error.
    Trace(
        "socket gen={} fd={} local_cid=0x{:04x} local_psm=0x{:04x} "
        "peer_cid=0x{:04x} peer_psm=0x{:04x} getsockname_errno={} "
        "getpeername_errno={}",
        m_connectGeneration, m_socket, HostToLe16(local.l2_cid),
        HostToLe16(local.l2_psm), HostToLe16(peer.l2_cid),
        HostToLe16(peer.l2_psm), localError, peerError);
  }

  void ResetTraceTraffic() {
    if (!m_traceEnabled) {
      return;
    }
    m_traceTxPackets = 0;
    m_traceRxPackets = 0;
    m_traceWouldBlock = 0;
    m_traceIgnoredNotifications = 0;
    m_traceSocketStart = std::chrono::steady_clock::now();
    m_traceLastSummary = m_traceSocketStart;
  }

  void TraceTraffic(bool received, size_t size) {
    if (!m_traceEnabled) {
      return;
    }
    auto now = std::chrono::steady_clock::now();
    auto count = received ? ++m_traceRxPackets : ++m_traceTxPackets;
    if (received) {
      m_traceLastRx = now;
    }
    if (count == 1) {
      Trace("first {} packet gen={} fd={} bytes={}", received ? "rx" : "tx",
            m_connectGeneration, m_socket, size);
    }
    if (count == 1 || now - m_traceLastSummary >= std::chrono::seconds{5}) {
      TraceConnection("traffic");
      m_traceLastSummary = now;
    }
  }

  void ConnectOnLoop(const BluetoothLEPacketClientConfig& config,
                     const bdaddr_t& remoteAddress,
                     const std::optional<GattUuids>& uuids, uint64_t request) {
    // Publish progress only once this attempt owns the transport, so a status
    // callback can cancel or replace it without the old attempt resuming.
    ResetConnectionOnLoop();
    uint64_t generation = ++m_connectGeneration;
    {
      std::scoped_lock lock{m_statusMutex};
      m_activeRequest = request;
      m_config = config;
      m_status.targetAddress = config.address;
      m_status.addressType = config.addressType;
      m_status.targetConfigured = true;
      m_status.error.clear();
      m_status.status =
          config.preferL2CAP ? "Connecting (L2CAP)" : "Connecting (GATT)";
      m_status.connecting = true;
      m_status.connected = false;
      m_status.transport = BluetoothPacketTransport::NONE;
    }
    Trace("begin attempt gen={} address={}", generation, config.address);

    m_gattUuids = uuids;
    m_remoteAddress = remoteAddress;

    if (config.pairOnConnect) {
      if (!SetConnecting("Checking Bluetooth pairing")) {
        return;
      }
      // BlueZ dispatches agent requests while Pair waits for user input.
      // Keep that work off the loop and discard results from canceled attempts.
      std::thread{[weak = weak_from_this(), config, remoteAddress, generation,
                   request] {
        auto result = linuxbluetooth::PairBlueZDevice(
            config.address, false,
            [&] {
              auto self = weak.lock();
              return !self || request != self->m_requestGeneration;
            },
            [&] {
              if (auto self = weak.lock()) {
                self->m_exec->Send([self, request, generation] {
                  if (request == self->m_requestGeneration &&
                      generation == self->m_connectGeneration) {
                    self->SetConnecting("Pairing", true);
                  }
                });
              }
            },
            config.addressType);
        if (auto self = weak.lock()) {
          self->m_exec->Send([self, config, remoteAddress, generation, request,
                              result = std::move(result)] {
            if (request != self->m_requestGeneration ||
                generation != self->m_connectGeneration) {
              return;
            }
            if (!result.paired) {
              self->FailConnection(result.error);
              return;
            }
            self->OpenPacketTransport(config, remoteAddress, generation);
          });
        }
      }}.detach();
      return;
    }
    OpenPacketTransport(config, remoteAddress, generation);
  }

  void OpenPacketTransport(const BluetoothLEPacketClientConfig& config,
                           const bdaddr_t& remoteAddress, uint64_t generation) {
    if (config.preferL2CAP) {
      ConnectL2CAPOnLoop(config, remoteAddress, generation);
    } else {
      ConnectGattOnLoop(config, remoteAddress, generation);
    }
  }

  bool ConfigureBluetoothSocket(int fd, std::string_view transportName) {
    if (SetCloseOnExecAndNonBlock(fd) < 0) {
      SetError(ErrnoString("Failed to configure Bluetooth socket"));
      return false;
    }

    bt_security security{};
    security.level =
        m_config.pairOnConnect ? WPI_BT_SECURITY_MEDIUM : WPI_BT_SECURITY_LOW;
    if (::setsockopt(fd, WPI_SOL_BLUETOOTH, WPI_BT_SECURITY, &security,
                     sizeof(security)) < 0) {
      SetError(ErrnoString("Failed to configure Bluetooth security"));
      return false;
    }

    sockaddr_l2 localAddr{};
    localAddr.l2_family = WPI_AF_BLUETOOTH;
    localAddr.l2_bdaddr_type = WPI_BDADDR_LE_PUBLIC;
    if (m_activeTransport == BluetoothPacketTransport::GATT) {
      localAddr.l2_cid = HostToLe16(WPI_L2CAP_CID_ATT);
    }
    if (::bind(fd, reinterpret_cast<sockaddr*>(&localAddr), sizeof(localAddr)) <
        0) {
      SetError(ErrnoString(
          std::format("Failed to bind Bluetooth {} socket", transportName)));
      return false;
    }

    return true;
  }

  bool StartSocketPoll(int fd) {
    m_poll = uv::Poll::Create(m_loop, fd);
    if (!m_poll) {
      SetError("Failed to create Bluetooth socket poll handle");
      return false;
    }

    std::weak_ptr<Impl> weakSelf = weak_from_this();
    std::weak_ptr<uv::Poll> weakPoll = m_poll;
    m_poll->error.connect([weakSelf, weakPoll](uv::Error error) {
      auto self = weakSelf.lock();
      auto poll = weakPoll.lock();
      if (self && poll && poll == self->m_poll) {
        self->HandlePollError(error);
      }
    });
    m_poll->pollEvent.connect([weakSelf, weakPoll](int events) {
      auto self = weakSelf.lock();
      auto poll = weakPoll.lock();
      if (!self || !poll || poll != self->m_poll) {
        return;
      }
      if (self->m_traceEnabled &&
          (self->IsConnecting() || (events & UV_DISCONNECT) != 0)) {
        self->Trace("poll gen={} fd={} events=0x{:x} transport={} gatt={}",
                    self->m_connectGeneration, self->m_socket, events,
                    TransportName(self->m_activeTransport),
                    GattStateName(self->m_gattState));
      }
      bool disconnected = (events & UV_DISCONNECT) != 0;
      if (disconnected && self->IsConnecting()) {
        self->HandleSocketDisconnect();
        return;
      }
      if (!disconnected && (events & UV_WRITABLE) != 0) {
        if (self->IsConnecting()) {
          self->CheckConnect();
        } else {
          self->FlushPendingPacket();
        }
      }
      // Handling a writable event can replace the socket during fallback.
      if (poll != self->m_poll) {
        return;
      }
      if ((events & UV_READABLE) != 0) {
        if (self->m_activeTransport == BluetoothPacketTransport::GATT) {
          self->ReadGattPackets();
        } else {
          self->ReadPackets();
        }
      }
      // A peer may close immediately after sending its final reply. Drain
      // that reply first, and don't close a replacement made by a callback.
      if (disconnected && poll == self->m_poll) {
        self->HandleSocketDisconnect();
      }
    });

    return true;
  }

  void ConnectL2CAPOnLoop(const BluetoothLEPacketClientConfig& config,
                          const bdaddr_t& remoteAddress, uint64_t generation) {
    m_activeTransport = BluetoothPacketTransport::L2CAP;

    int fd =
        ::socket(WPI_AF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTOCOL_L2CAP);
    if (fd < 0) {
      BeginGattFallback(ErrnoString("Failed to create Bluetooth L2CAP socket"),
                        config, remoteAddress, generation);
      return;
    }

    m_socket = fd;
    ResetTraceTraffic();
    TraceConnection("socket created");

    if (!ConfigureBluetoothSocket(fd, "L2CAP")) {
      BeginGattFallback(GetStatus().error, config, remoteAddress, generation);
      return;
    }

    sockaddr_l2 remoteAddr{};
    remoteAddr.l2_family = WPI_AF_BLUETOOTH;
    remoteAddr.l2_psm = HostToLe16(config.psm);
    remoteAddr.l2_bdaddr = remoteAddress;
    remoteAddr.l2_bdaddr_type =
        config.addressType == BluetoothAddressType::PUBLIC
            ? WPI_BDADDR_LE_PUBLIC
            : WPI_BDADDR_LE_RANDOM;

    int result = ::connect(fd, reinterpret_cast<sockaddr*>(&remoteAddr),
                           sizeof(remoteAddr));
    Trace("connect() gen={} fd={} result={} errno={}", m_connectGeneration, fd,
          result, result < 0 ? errno : 0);
    TraceSocket("connect submitted");
    if (result < 0 && errno != EINPROGRESS) {
      HandleConnectError(errno);
      return;
    }

    if (!StartSocketPoll(fd)) {
      BeginGattFallback(GetStatus().error, config, remoteAddress, generation);
      return;
    }

    if (!SetConnecting("Connecting (L2CAP)")) {
      return;
    }
    if (!StartConnectTimer()) {
      BeginGattFallback(GetStatus().error, config, remoteAddress, generation);
      return;
    }

    if (result == 0) {
      CheckConnect();
    } else {
      m_poll->Start(UV_WRITABLE | UV_DISCONNECT);
    }
  }

  void ConnectGattOnLoop(const BluetoothLEPacketClientConfig& config,
                         const bdaddr_t& remoteAddress, uint64_t generation) {
    if (!m_gattUuids) {
      SetError("Bluetooth GATT UUIDs must use 128-bit UUID string form");
      return;
    }

    m_activeTransport = BluetoothPacketTransport::GATT;
    ResetGattDiscovery();
    m_gattBlueZDisconnectAttempted = false;
    m_gattSocketRetryAttempted = false;

    ConnectGattSocketOnLoop(config, remoteAddress, generation);
  }

  bool StartGattBlueZDisconnectRetryOnLoop(
      const BluetoothLEPacketClientConfig& config,
      const bdaddr_t& remoteAddress, uint64_t generation) {
    if (m_gattBlueZDisconnectAttempted) {
      return false;
    }

    // Fixed ATT CID ownership is exclusive. BlueZ may still own it after
    // pairing; Device1.Disconnect releases the whole device, including other
    // profiles. See wpinet/doc/bluetooth-le.adoc for the ownership and queueing
    // tradeoffs of direct ATT versus BlueZ acquired descriptors.
    TraceSocket("GATT EBUSY: requesting BlueZ disconnect before retry");
    m_gattBlueZDisconnectAttempted = true;
    CloseSocket();
    m_activeTransport = BluetoothPacketTransport::GATT;
    ResetGattDiscovery();
    m_gattBlueZDisconnectPending = true;
    if (!UpdateConnectionStatus([](auto& status) {
          status.connecting = true;
          status.connected = false;
          status.transport = BluetoothPacketTransport::NONE;
          status.error.clear();
          status.status = "Bluetooth GATT socket busy; retrying";
        })) {
      return true;
    }
    if (!StartConnectTimer()) {
      if (generation == m_connectGeneration) {
        m_gattBlueZDisconnectPending = false;
        CloseSocket();
      }
      return true;
    }

    std::weak_ptr<Impl> weakSelf = weak_from_this();
    std::thread{[weakSelf, config, remoteAddress, generation] {
      std::string bluezDisconnectError;
      bool disconnected = linuxbluetooth::DisconnectBlueZDevice(
          config.address, config.addressType, &bluezDisconnectError);

      if (auto self = weakSelf.lock()) {
        self->m_exec->Send([self, config, remoteAddress, generation,
                            disconnected,
                            error = std::move(bluezDisconnectError)] {
          self->Trace("BlueZ disconnect gen={} success={} error={}", generation,
                      disconnected, error);
          self->FinishGattBlueZDisconnectOnLoop(config, remoteAddress,
                                                generation);
        });
      }
    }}.detach();
    return true;
  }

  void FinishGattBlueZDisconnectOnLoop(
      const BluetoothLEPacketClientConfig& config,
      const bdaddr_t& remoteAddress, uint64_t generation) {
    if (generation != m_connectGeneration || !m_gattBlueZDisconnectPending ||
        m_activeTransport != BluetoothPacketTransport::GATT) {
      Trace("ignoring stale BlueZ retry gen={} current_gen={}", generation,
            m_connectGeneration);
      return;
    }

    TraceConnection("retrying GATT socket after BlueZ disconnect");
    m_gattBlueZDisconnectPending = false;
    ConnectGattSocketOnLoop(config, remoteAddress, generation);
  }

  bool StartSocketRetryOnLoop(SocketRetry cause) {
    bool retryLink = cause == SocketRetry::LINK_ENOSYS;
    bool& attempted =
        retryLink ? m_linkRetryAttempted : m_gattSocketRetryAttempted;
    if (attempted) {
      return false;
    }
    auto timer = uv::Timer::Create(m_loop);
    if (!timer) {
      return false;
    }

    auto delay = retryLink ? LINK_RETRY_DELAY : GATT_SOCKET_RETRY_DELAY;
    Trace("scheduling {} retry gen={} delay_ms={}",
          retryLink ? "link ENOSYS" : "GATT ENOMEM", m_connectGeneration,
          delay.count());
    attempted = true;
    CloseSocket();
    m_socketRetryTimer = timer;
    if (!UpdateConnectionStatus([&](auto& status) {
          status.error.clear();
          status.status = retryLink ? "Retrying Bluetooth connection"
                                    : "Retrying Bluetooth GATT connection";
        })) {
      return true;
    }

    std::weak_ptr<Impl> weakSelf = weak_from_this();
    timer->timeout.connect([weakSelf, generation = m_connectGeneration,
                            retryLink] {
      auto self = weakSelf.lock();
      if (!self || generation != self->m_connectGeneration ||
          self->m_activeRequest != self->m_requestGeneration ||
          !self->m_socketRetryTimer) {
        return;
      }
      self->m_socketRetryTimer->Close();
      self->m_socketRetryTimer.reset();
      if (retryLink) {
        self->TraceConnection("retrying L2CAP after ENOSYS on both transports");
        self->ConnectL2CAPOnLoop(self->m_config, self->m_remoteAddress,
                                 generation);
      } else {
        self->TraceConnection("retrying GATT socket after ENOMEM");
        self->m_activeTransport = BluetoothPacketTransport::GATT;
        self->ConnectGattSocketOnLoop(self->m_config, self->m_remoteAddress,
                                      generation);
      }
    });
    timer->Start(delay);
    return true;
  }

  // Linux can report ENOSYS when the LE link fails during establishment.
  // Retry only if both socket opens failed this way, before ATT discovery.
  void HandleConnectError(int socketError, std::string error = {}) {
    if (error.empty()) {
      error = std::format("Failed to connect Bluetooth {} socket: {}",
                          TransportName(m_activeTransport),
                          std::strerror(socketError));
    }
    if (m_activeTransport == BluetoothPacketTransport::L2CAP) {
      m_l2capEnosys = socketError == ENOSYS;
      BeginGattFallback(error, m_config, m_remoteAddress, m_connectGeneration);
      return;
    }
    if (std::exchange(m_l2capEnosys, false) && socketError == ENOSYS &&
        m_gattState == GattDiscoveryState::IDLE &&
        StartSocketRetryOnLoop(SocketRetry::LINK_ENOSYS)) {
      return;
    }
    if (socketError == EBUSY &&
        StartGattBlueZDisconnectRetryOnLoop(m_config, m_remoteAddress,
                                            m_connectGeneration)) {
      return;
    }
    FailConnection(error);
  }

  void ConnectGattSocketOnLoop(const BluetoothLEPacketClientConfig& config,
                               const bdaddr_t& remoteAddress,
                               uint64_t generation) {
    int fd =
        ::socket(WPI_AF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTOCOL_L2CAP);
    if (fd < 0) {
      FailConnection(ErrnoString("Failed to create Bluetooth GATT socket"));
      return;
    }

    m_socket = fd;
    ResetTraceTraffic();
    TraceConnection("socket created");

    if (!ConfigureBluetoothSocket(fd, "GATT")) {
      if (generation == m_connectGeneration) {
        CloseSocket();
      }
      return;
    }

    sockaddr_l2 remoteAddr{};
    remoteAddr.l2_family = WPI_AF_BLUETOOTH;
    remoteAddr.l2_cid = HostToLe16(WPI_L2CAP_CID_ATT);
    remoteAddr.l2_bdaddr = remoteAddress;
    remoteAddr.l2_bdaddr_type =
        config.addressType == BluetoothAddressType::PUBLIC
            ? WPI_BDADDR_LE_PUBLIC
            : WPI_BDADDR_LE_RANDOM;

    int result = ::connect(fd, reinterpret_cast<sockaddr*>(&remoteAddr),
                           sizeof(remoteAddr));
    Trace("connect() gen={} fd={} result={} errno={}", m_connectGeneration, fd,
          result, result < 0 ? errno : 0);
    TraceSocket("connect submitted");
    if (result < 0 && errno != EINPROGRESS) {
      int connectError = errno;
      // hci_chan_create() can refuse a link marked HCI_CONN_DROP.
      if (connectError == ENOMEM) {
        m_l2capEnosys = false;
        if (StartSocketRetryOnLoop(SocketRetry::GATT_ENOMEM)) {
          return;
        }
      }
      HandleConnectError(connectError);
      return;
    }

    if (!StartSocketPoll(fd)) {
      if (generation == m_connectGeneration) {
        CloseSocket();
      }
      return;
    }

    if (!SetConnecting("Connecting (GATT)")) {
      return;
    }
    if (!StartConnectTimer()) {
      if (generation == m_connectGeneration) {
        CloseSocket();
      }
      return;
    }

    if (result == 0) {
      CheckConnect();
    } else {
      m_poll->Start(UV_WRITABLE | UV_DISCONNECT);
    }
  }

  void BeginGattFallback(std::string_view l2capError,
                         const BluetoothLEPacketClientConfig& config,
                         const bdaddr_t& remoteAddress, uint64_t generation) {
    if (generation != m_connectGeneration) {
      return;
    }
    Trace("L2CAP -> GATT fallback gen={} reason={}", generation, l2capError);
    CloseSocket();
    if (!UpdateConnectionStatus([&](auto& status) {
          status.connecting = true;
          status.connected = false;
          status.transport = BluetoothPacketTransport::NONE;
          status.error = l2capError;
          status.status = "L2CAP unavailable; connecting GATT";
        })) {
      return;
    }
    ConnectGattOnLoop(config, remoteAddress, generation);
  }

  void CloseSocket() {
    if (m_socket >= 0) {
      TraceSocket("closing socket");
    }
    m_pendingPacket.clear();
    {
      std::scoped_lock lock{m_statusMutex};
      // Invalidate both socket-buffered packets and sends waiting for the loop.
      ++m_sendGeneration;
      m_sendPending = false;
    }
    StopConnectTimer();
    if (m_socketRetryTimer) {
      m_socketRetryTimer->Stop();
      m_socketRetryTimer->Close();
      m_socketRetryTimer.reset();
    }

    if (m_poll) {
      if (!m_poll->IsClosing()) {
        m_poll->Stop();
        m_poll->Close();
      }
      m_poll.reset();
    }

    if (m_socket >= 0) {
      ::close(m_socket);
      m_socket = -1;
    }

    m_activeTransport = BluetoothPacketTransport::NONE;
    m_gattState = GattDiscoveryState::IDLE;
  }

  bool StartConnectTimer() {
    if (!m_connectTimer) {
      m_connectTimer = uv::Timer::Create(m_loop);
      if (!m_connectTimer) {
        SetError("Failed to create Bluetooth connection timer");
        return false;
      }

      std::weak_ptr<Impl> weakSelf = weak_from_this();
      m_connectTimer->timeout.connect([weakSelf] {
        if (auto self = weakSelf.lock()) {
          self->HandleConnectTimeout();
        }
      });
    }

    TraceConnection("starting 8000 ms connect timer");
    m_connectTimer->Start(BLUETOOTH_CONNECT_TIMEOUT);
    return true;
  }

  void StopConnectTimer() {
    if (m_connectTimer && !m_connectTimer->IsClosing()) {
      m_connectTimer->Stop();
    }
  }

  bool IsConnecting() const {
    std::scoped_lock lock{m_statusMutex};
    return m_status.connecting && !m_status.connected;
  }

  void HandlePollError(uv::Error pollError) {
    Trace("poll error gen={} fd={} code={} name={} message={}",
          m_connectGeneration, m_socket, pollError.code(), pollError.name(),
          pollError.str());

    // libuv reports POLLERR as UV_EBADF and stops polling. The descriptor can
    // still be valid; SO_ERROR gives the actual Bluetooth connection failure.
    int socketError = 0;
    socklen_t size = sizeof(socketError);
    int result =
        ::getsockopt(m_socket, SOL_SOCKET, SO_ERROR, &socketError, &size);
    int queryError = result < 0 ? errno : 0;
    Trace("poll SO_ERROR gen={} fd={} error={} query_errno={}",
          m_connectGeneration, m_socket, socketError, queryError);

    // A zero SO_ERROR must not turn a failed/stopped poll into a connection.
    std::string error = std::format(
        "Bluetooth {} socket poll failed: {}", TransportName(m_activeTransport),
        socketError != 0 ? std::strerror(socketError) : pollError.str());
    if (IsConnecting()) {
      HandleConnectError(socketError, std::move(error));
    } else {
      FailConnection(error);
    }
  }

  void HandleSocketDisconnect() {
    if (m_activeTransport == BluetoothPacketTransport::L2CAP &&
        IsConnecting()) {
      BeginGattFallback("Bluetooth L2CAP connection closed", m_config,
                        m_remoteAddress, m_connectGeneration);
      return;
    }

    CloseOnLoop("Bluetooth connection closed");
  }

  void HandleConnectTimeout() {
    if (m_activeTransport == BluetoothPacketTransport::NONE ||
        !IsConnecting()) {
      return;
    }

    TraceSocket("connect timeout");
    if (m_activeTransport == BluetoothPacketTransport::L2CAP) {
      BeginGattFallback("Bluetooth L2CAP connection timed out", m_config,
                        m_remoteAddress, m_connectGeneration);
      return;
    }

    FailConnection("Bluetooth GATT connection timed out");
  }

  // Release transport state without notifying the caller. Connect and failure
  // paths publish their new state after this reset; destruction stays silent.
  void ResetConnectionOnLoop() {
    Trace("reset connection on loop gen={}", m_connectGeneration);
    ++m_connectGeneration;
    m_gattBlueZDisconnectPending = false;
    m_l2capEnosys = false;
    m_linkRetryAttempted = false;
    CloseSocket();
    std::scoped_lock lock{m_statusMutex};
    m_status.connecting = false;
    m_status.pairing = false;
    m_status.connected = false;
    m_status.transport = BluetoothPacketTransport::NONE;
  }

  void CloseOnLoop(std::string_view reason) {
    ResetConnectionOnLoop();
    UpdateStatus([&](auto& status) { status.status = reason; });
  }

  void CheckConnect() {
    if (m_socket < 0) {
      return;
    }

    int socketError = 0;
    socklen_t socketErrorLen = sizeof(socketError);
    if (::getsockopt(m_socket, SOL_SOCKET, SO_ERROR, &socketError,
                     &socketErrorLen) < 0) {
      std::string error = ErrnoString("Failed to query Bluetooth connection");
      if (m_activeTransport == BluetoothPacketTransport::L2CAP) {
        BeginGattFallback(error, m_config, m_remoteAddress,
                          m_connectGeneration);
      } else {
        FailConnection(error);
      }
      return;
    }

    Trace("SO_ERROR gen={} fd={} error={}", m_connectGeneration, m_socket,
          socketError);
    TraceSocket("connect completion");
    if (socketError != 0) {
      HandleConnectError(socketError);
      return;
    }

    if (auto poll = m_poll) {
      poll->Start(UV_READABLE | UV_DISCONNECT);
      if (poll != m_poll) {
        return;
      }
    }
    if (m_activeTransport == BluetoothPacketTransport::GATT) {
      StartGattDiscovery();
      return;
    }

    StopConnectTimer();
    UpdateStatus([](auto& status) {
      status.connecting = false;
      status.pairing = false;
      status.connected = true;
      status.transport = BluetoothPacketTransport::L2CAP;
      status.status = "Connected (L2CAP)";
      status.error.clear();
    });
  }

  void ReadPackets() {
    if (m_socket < 0) {
      return;
    }

    uint64_t generation = m_connectGeneration;
    std::vector<uint8_t> packet(m_config.maxPacketSize);
    while (generation == m_connectGeneration && m_socket >= 0) {
      ssize_t received = ReceivePacket(m_socket, packet);
      if (received > 0) {
        TraceTraffic(true, received);
        UpdateStatus([](auto& status) { ++status.packetsReceived; });
        // A status callback may disconnect or replace the connection.
        if (generation != m_connectGeneration || m_shuttingDown) {
          return;
        }
        m_packetCallback({packet.data(), static_cast<size_t>(received)});
        continue;
      }

      if (received == 0) {
        CloseOnLoop("Bluetooth connection closed");
        return;
      }

      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return;
      }

      FailConnection(ErrnoString("Bluetooth receive failed"));
      return;
    }
  }

  void ResetGattDiscovery() {
    m_gattState = GattDiscoveryState::IDLE;
    m_gattRequestedMtu = DEFAULT_ATT_MTU;
    m_gattMtu = DEFAULT_ATT_MTU;
    m_gattServiceStartHandle = 0;
    m_gattServiceEndHandle = 0;
    m_gattControlValueHandle = 0;
    m_gattStatusDeclarationHandle = 0;
    m_gattStatusValueHandle = 0;
    m_gattStatusCccdHandle = 0;
    m_gattSearchStartHandle = 0;
    m_gattDescriptorEndHandle = 0;
    m_gattCharacteristics.clear();
  }

  void FailConnection(std::string_view error) {
    ResetConnectionOnLoop();
    SetError(error);
  }

  bool SendGattPdu(std::span<const uint8_t> pdu) {
    if (m_socket < 0) {
      return false;
    }

    ssize_t sent = ::send(m_socket, pdu.data(), pdu.size(), MSG_NOSIGNAL);
    Trace(
        "ATT request gen={} fd={} state={} opcode=0x{:02x} bytes={} "
        "send_result={} errno={}",
        m_connectGeneration, m_socket, GattStateName(m_gattState),
        pdu.empty() ? 0 : pdu[0], pdu.size(), sent, sent < 0 ? errno : 0);
    if (sent == static_cast<ssize_t>(pdu.size())) {
      return true;
    }

    if (sent < 0) {
      FailConnection(ErrnoString("Bluetooth GATT send failed"));
    } else {
      FailConnection("Bluetooth GATT send was truncated");
    }
    return false;
  }

  void StartGattDiscovery() {
    if (!UpdateConnectionStatus([](auto& status) {
          status.status = "Negotiating Bluetooth GATT MTU";
          status.connecting = true;
          status.connected = false;
          status.transport = BluetoothPacketTransport::NONE;
        })) {
      return;
    }

    m_gattRequestedMtu = static_cast<uint16_t>(std::min<size_t>(
        MAX_ATT_MTU,
        std::max<size_t>(DEFAULT_ATT_MTU, m_config.maxPacketSize + 3)));

    std::vector<uint8_t> request;
    request.push_back(ATT_OP_EXCHANGE_MTU_REQUEST);
    AppendLe16(&request, m_gattRequestedMtu);
    m_gattState = GattDiscoveryState::WAIT_MTU_RESPONSE;
    SendGattPdu(request);
  }

  void SendGattFindServiceRequest() {
    if (static_cast<size_t>(m_gattMtu - 3) < m_config.minReceivePacketSize) {
      FailConnection(
          std::format("Bluetooth GATT MTU supports {} bytes; {} required",
                      m_gattMtu - 3, m_config.minReceivePacketSize));
      return;
    }
    if (!UpdateConnectionStatus([](auto& status) {
          status.status = "Discovering Bluetooth GATT service";
        })) {
      return;
    }

    std::vector<uint8_t> request;
    request.push_back(ATT_OP_FIND_BY_TYPE_VALUE_REQUEST);
    AppendLe16(&request, 0x0001);
    AppendLe16(&request, 0xffff);
    AppendUuid16(&request, GATT_PRIMARY_SERVICE_UUID);
    request.insert(request.end(), m_gattUuids->service.begin(),
                   m_gattUuids->service.end());
    m_gattState = GattDiscoveryState::WAIT_SERVICE_RESPONSE;
    SendGattPdu(request);
  }

  void SendGattReadCharacteristicsRequest() {
    if (!UpdateConnectionStatus([](auto& status) {
          status.status = "Discovering Bluetooth GATT characteristics";
        })) {
      return;
    }

    std::vector<uint8_t> request;
    request.push_back(ATT_OP_READ_BY_TYPE_REQUEST);
    AppendLe16(&request, m_gattSearchStartHandle);
    AppendLe16(&request, m_gattServiceEndHandle);
    AppendUuid16(&request, GATT_CHARACTERISTIC_UUID);
    m_gattState = GattDiscoveryState::WAIT_CHARACTERISTIC_RESPONSE;
    SendGattPdu(request);
  }

  void SendGattFindDescriptorRequest() {
    if (!UpdateConnectionStatus([](auto& status) {
          status.status = "Discovering Bluetooth GATT notification descriptor";
        })) {
      return;
    }

    std::vector<uint8_t> request;
    request.push_back(ATT_OP_FIND_INFORMATION_REQUEST);
    AppendLe16(&request, m_gattSearchStartHandle);
    AppendLe16(&request, m_gattDescriptorEndHandle);
    m_gattState = GattDiscoveryState::WAIT_DESCRIPTOR_RESPONSE;
    SendGattPdu(request);
  }

  void SendGattWriteCccdRequest() {
    if (!UpdateConnectionStatus([](auto& status) {
          status.status = "Enabling Bluetooth GATT notifications";
        })) {
      return;
    }

    std::vector<uint8_t> request;
    request.push_back(ATT_OP_WRITE_REQUEST);
    AppendLe16(&request, m_gattStatusCccdHandle);
    AppendLe16(&request, 0x0001);
    m_gattState = GattDiscoveryState::WAIT_CCCD_WRITE_RESPONSE;
    SendGattPdu(request);
  }

  void HandleGattError(std::span<const uint8_t> pdu) {
    if (pdu.size() < 5) {
      FailConnection("Malformed Bluetooth GATT error response");
      return;
    }

    uint8_t requestOpcode = pdu[1];
    uint8_t errorCode = pdu[4];
    Trace("ATT error gen={} request=0x{:02x} handle=0x{:04x} error=0x{:02x}",
          m_connectGeneration, requestOpcode,
          wpi::util::support::endian::read16le(pdu.data() + 2), errorCode);
    if (m_gattState == GattDiscoveryState::WAIT_MTU_RESPONSE &&
        requestOpcode == ATT_OP_EXCHANGE_MTU_REQUEST) {
      m_gattMtu = DEFAULT_ATT_MTU;
      SendGattFindServiceRequest();
      return;
    }

    // A service can span several Read By Type replies. "Attribute Not Found"
    // on the next page ends the search so we can inspect the handles collected.
    if (m_gattState == GattDiscoveryState::WAIT_CHARACTERISTIC_RESPONSE &&
        requestOpcode == ATT_OP_READ_BY_TYPE_REQUEST &&
        errorCode == ATT_ERROR_ATTRIBUTE_NOT_FOUND &&
        !m_gattCharacteristics.empty()) {
      FinishGattCharacteristicDiscovery();
      return;
    }

    if (m_gattState == GattDiscoveryState::WAIT_DESCRIPTOR_RESPONSE &&
        requestOpcode == ATT_OP_FIND_INFORMATION_REQUEST &&
        errorCode == ATT_ERROR_ATTRIBUTE_NOT_FOUND) {
      FailConnection(
          "Bluetooth GATT status notification descriptor was not found");
      return;
    }

    FailConnection("Bluetooth GATT discovery failed");
  }

  void HandleGattMtuResponse(std::span<const uint8_t> pdu) {
    if (m_gattState != GattDiscoveryState::WAIT_MTU_RESPONSE) {
      return;
    }
    if (pdu.size() < 3) {
      FailConnection("Malformed Bluetooth GATT MTU response");
      return;
    }

    uint16_t serverMtu = wpi::util::support::endian::read16le(pdu.data() + 1);
    m_gattMtu = std::max<uint16_t>(
        DEFAULT_ATT_MTU, std::min<uint16_t>(m_gattRequestedMtu, serverMtu));
    Trace("GATT MTU gen={} requested={} server={} negotiated={}",
          m_connectGeneration, m_gattRequestedMtu, serverMtu, m_gattMtu);
    SendGattFindServiceRequest();
  }

  void HandleGattServiceResponse(std::span<const uint8_t> pdu) {
    if (m_gattState != GattDiscoveryState::WAIT_SERVICE_RESPONSE) {
      return;
    }
    if (pdu.size() < 5 || ((pdu.size() - 1) % 4) != 0) {
      FailConnection("Malformed Bluetooth GATT service response");
      return;
    }

    m_gattServiceStartHandle =
        wpi::util::support::endian::read16le(pdu.data() + 1);
    m_gattServiceEndHandle =
        wpi::util::support::endian::read16le(pdu.data() + 3);
    if (m_gattServiceStartHandle == 0 ||
        m_gattServiceStartHandle > m_gattServiceEndHandle) {
      FailConnection("Bluetooth GATT service has an invalid handle range");
      return;
    }

    m_gattSearchStartHandle = m_gattServiceStartHandle;
    SendGattReadCharacteristicsRequest();
  }

  void HandleGattCharacteristicResponse(std::span<const uint8_t> pdu) {
    if (m_gattState != GattDiscoveryState::WAIT_CHARACTERISTIC_RESPONSE) {
      return;
    }
    if (pdu.size() < 2) {
      FailConnection("Malformed Bluetooth GATT characteristic response");
      return;
    }

    // Each characteristic entry contains a declaration handle (2 bytes),
    // properties (1), a value handle (2), and a 16- or 128-bit UUID.
    size_t entryLength = pdu[1];
    if (entryLength < 7 || ((pdu.size() - 2) % entryLength) != 0) {
      FailConnection("Malformed Bluetooth GATT characteristic entry");
      return;
    }

    uint16_t lastDeclarationHandle = 0;
    for (size_t offset = 2; offset + entryLength <= pdu.size();
         offset += entryLength) {
      GattCharacteristicInfo characteristic;
      characteristic.declarationHandle =
          wpi::util::support::endian::read16le(pdu.data() + offset);
      characteristic.valueHandle =
          wpi::util::support::endian::read16le(pdu.data() + offset + 3);
      if (entryLength == 21) {
        characteristic.hasUuid128 = true;
        std::copy_n(pdu.begin() + offset + 5, characteristic.uuid128.size(),
                    characteristic.uuid128.begin());
      }

      if (characteristic.declarationHandle == 0 ||
          characteristic.valueHandle == 0) {
        FailConnection("Bluetooth GATT characteristic has an invalid handle");
        return;
      }

      if (characteristic.hasUuid128) {
        if (Uuid128Equals(characteristic.uuid128, m_gattUuids->control)) {
          m_gattControlValueHandle = characteristic.valueHandle;
        } else if (Uuid128Equals(characteristic.uuid128, m_gattUuids->status)) {
          m_gattStatusDeclarationHandle = characteristic.declarationHandle;
          m_gattStatusValueHandle = characteristic.valueHandle;
        }
      }

      lastDeclarationHandle = characteristic.declarationHandle;
      m_gattCharacteristics.emplace_back(characteristic);
    }

    if (lastDeclarationHandle == 0 ||
        lastDeclarationHandle >= m_gattServiceEndHandle) {
      FinishGattCharacteristicDiscovery();
      return;
    }

    m_gattSearchStartHandle = lastDeclarationHandle + 1;
    SendGattReadCharacteristicsRequest();
  }

  void FinishGattCharacteristicDiscovery() {
    if (m_gattControlValueHandle == 0 || m_gattStatusValueHandle == 0) {
      FailConnection("Bluetooth GATT packet characteristics were not found");
      return;
    }

    std::sort(m_gattCharacteristics.begin(), m_gattCharacteristics.end(),
              [](const auto& a, const auto& b) {
                return a.declarationHandle < b.declarationHandle;
              });

    // Descriptors follow their characteristic value and end before the next
    // characteristic declaration or at the end of the service.
    uint16_t descriptorEndHandle = m_gattServiceEndHandle;
    for (const auto& characteristic : m_gattCharacteristics) {
      if (characteristic.declarationHandle > m_gattStatusDeclarationHandle) {
        descriptorEndHandle = characteristic.declarationHandle - 1;
        break;
      }
    }

    if (m_gattStatusValueHandle == std::numeric_limits<uint16_t>::max() ||
        m_gattStatusValueHandle + 1 > descriptorEndHandle) {
      FailConnection(
          "Bluetooth GATT status notification descriptor was not found");
      return;
    }

    m_gattSearchStartHandle = m_gattStatusValueHandle + 1;
    m_gattDescriptorEndHandle = descriptorEndHandle;
    SendGattFindDescriptorRequest();
  }

  void HandleGattDescriptorResponse(std::span<const uint8_t> pdu) {
    if (m_gattState != GattDiscoveryState::WAIT_DESCRIPTOR_RESPONSE) {
      return;
    }
    if (pdu.size() < 2) {
      FailConnection("Malformed Bluetooth GATT descriptor response");
      return;
    }

    // Each entry pairs a 2-byte handle with a UUID. Format 1 carries 16-bit
    // UUIDs (including the CCCD), and format 2 carries 128-bit UUIDs.
    uint8_t format = pdu[1];
    size_t entryLength = format == 0x01 ? 4 : 18;
    if ((format != 0x01 && format != 0x02) ||
        ((pdu.size() - 2) % entryLength) != 0) {
      FailConnection("Malformed Bluetooth GATT descriptor entry");
      return;
    }

    uint16_t lastHandle = 0;
    for (size_t offset = 2; offset + entryLength <= pdu.size();
         offset += entryLength) {
      uint16_t handle =
          wpi::util::support::endian::read16le(pdu.data() + offset);
      if (format == 0x01) {
        uint16_t uuid =
            wpi::util::support::endian::read16le(pdu.data() + offset + 2);
        if (uuid == GATT_CLIENT_CHARACTERISTIC_CONFIG_UUID) {
          m_gattStatusCccdHandle = handle;
          SendGattWriteCccdRequest();
          return;
        }
      }
      lastHandle = handle;
    }

    if (lastHandle == 0 || lastHandle >= m_gattDescriptorEndHandle) {
      FailConnection(
          "Bluetooth GATT status notification descriptor was not found");
      return;
    }

    m_gattSearchStartHandle = lastHandle + 1;
    SendGattFindDescriptorRequest();
  }

  void HandleGattWriteResponse(std::span<const uint8_t> pdu) {
    (void)pdu;
    if (m_gattState != GattDiscoveryState::WAIT_CCCD_WRITE_RESPONSE) {
      return;
    }

    m_gattState = GattDiscoveryState::CONNECTED;
    Trace(
        "GATT ready gen={} service=0x{:04x}-0x{:04x} control=0x{:04x} "
        "status=0x{:04x} cccd=0x{:04x} mtu={}",
        m_connectGeneration, m_gattServiceStartHandle, m_gattServiceEndHandle,
        m_gattControlValueHandle, m_gattStatusValueHandle,
        m_gattStatusCccdHandle, m_gattMtu);
    StopConnectTimer();
    UpdateStatus([](auto& status) {
      status.connecting = false;
      status.pairing = false;
      status.connected = true;
      status.transport = BluetoothPacketTransport::GATT;
      status.status = "Connected (GATT)";
      status.error.clear();
    });
  }

  void HandleGattNotification(std::span<const uint8_t> pdu) {
    if (pdu.size() < 3) {
      return;
    }
    uint16_t handle = wpi::util::support::endian::read16le(pdu.data() + 1);
    if (handle != m_gattStatusValueHandle) {
      if (m_traceEnabled && ++m_traceIgnoredNotifications == 1) {
        Trace("ignoring notification gen={} handle=0x{:04x} expected=0x{:04x}",
              m_connectGeneration, handle, m_gattStatusValueHandle);
      }
      return;
    }

    auto packet = pdu.subspan(3);
    if (packet.empty()) {
      return;
    }

    TraceTraffic(true, packet.size());
    uint64_t generation = m_connectGeneration;
    UpdateStatus([](auto& status) { ++status.packetsReceived; });
    // A status callback may disconnect or replace the connection.
    if (generation != m_connectGeneration || m_shuttingDown) {
      return;
    }
    m_packetCallback(packet);
  }

  void HandleGattPdu(std::span<const uint8_t> pdu) {
    if (pdu.empty()) {
      return;
    }

    if (pdu[0] != ATT_OP_NOTIFICATION) {
      Trace("ATT response gen={} fd={} state={} opcode=0x{:02x} bytes={}",
            m_connectGeneration, m_socket, GattStateName(m_gattState), pdu[0],
            pdu.size());
    }
    switch (pdu[0]) {
      case ATT_OP_ERROR_RESPONSE:
        HandleGattError(pdu);
        break;
      case ATT_OP_EXCHANGE_MTU_RESPONSE:
        HandleGattMtuResponse(pdu);
        break;
      case ATT_OP_FIND_BY_TYPE_VALUE_RESPONSE:
        HandleGattServiceResponse(pdu);
        break;
      case ATT_OP_READ_BY_TYPE_RESPONSE:
        HandleGattCharacteristicResponse(pdu);
        break;
      case ATT_OP_FIND_INFORMATION_RESPONSE:
        HandleGattDescriptorResponse(pdu);
        break;
      case ATT_OP_WRITE_RESPONSE:
        HandleGattWriteResponse(pdu);
        break;
      case ATT_OP_NOTIFICATION:
        HandleGattNotification(pdu);
        break;
      default:
        FailConnection("Unexpected Bluetooth GATT response");
        break;
    }
  }

  void ReadGattPackets() {
    if (m_socket < 0) {
      return;
    }

    uint64_t generation = m_connectGeneration;
    std::vector<uint8_t> pdu(
        std::max<size_t>(m_gattMtu, m_config.maxPacketSize + 3));
    while (generation == m_connectGeneration && m_socket >= 0) {
      ssize_t received = ReceivePacket(m_socket, pdu);
      if (received > 0) {
        HandleGattPdu({pdu.data(), static_cast<size_t>(received)});
        continue;
      }

      if (received == 0) {
        CloseOnLoop("Bluetooth connection closed");
        return;
      }

      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return;
      }

      FailConnection(ErrnoString("Bluetooth GATT receive failed"));
      return;
    }
  }

  void ReleaseSendSlot(uint64_t generation) {
    std::scoped_lock lock{m_statusMutex};
    if (generation == m_sendGeneration && m_pendingPacket.empty()) {
      m_sendPending = false;
    }
  }

  bool SendOnLoop(std::span<const uint8_t> packet, BluetoothPacketSendMode mode,
                  uint64_t generation,
                  std::chrono::steady_clock::time_point deadline) {
    wpi::util::scope_exit releaseSlot{[&] { ReleaseSendSlot(generation); }};
    {
      std::scoped_lock lock{m_statusMutex};
      if (generation != m_sendGeneration ||
          m_activeRequest != m_requestGeneration || !m_status.connected) {
        return false;
      }
    }
    if (m_socket < 0 || !m_pendingPacket.empty()) {
      return false;
    }

    std::vector<uint8_t> pdu;
    if (m_activeTransport == BluetoothPacketTransport::GATT) {
      if (m_gattState != GattDiscoveryState::CONNECTED ||
          m_gattControlValueHandle == 0) {
        return false;
      }
      if (packet.size() + 3 > m_gattMtu) {
        FailConnection("Packet is larger than Bluetooth GATT write MTU");
        return false;
      }
      pdu.resize(packet.size() + 3);
      pdu[0] = ATT_OP_WRITE_COMMAND;
      wpi::util::support::endian::write16le(pdu.data() + 1,
                                            m_gattControlValueHandle);
      std::copy(packet.begin(), packet.end(), pdu.begin() + 3);
    } else {
      pdu.assign(packet.begin(), packet.end());
    }
    return SendPdu(pdu, mode, deadline);
  }

  bool SendPdu(std::span<const uint8_t> pdu, BluetoothPacketSendMode mode,
               std::chrono::steady_clock::time_point deadline) {
    ssize_t sent;
    {
      // Serialize the nonblocking write with acceptance of a replacement.
      // This also covers a pending packet retried on a writable event.
      std::scoped_lock lock{m_statusMutex};
      if (m_activeRequest != m_requestGeneration) {
        return false;
      }
      do {
        if (std::chrono::steady_clock::now() >= deadline) {
          return false;
        }
        sent = ::send(m_socket, pdu.data(), pdu.size(), MSG_NOSIGNAL);
      } while (sent < 0 && errno == EINTR);
    }
    if (sent == static_cast<ssize_t>(pdu.size())) {
      TraceTraffic(false, pdu.size());
      UpdateStatus([](auto& status) { ++status.packetsSent; });
      return true;
    }
    if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (m_traceEnabled && ++m_traceWouldBlock == 1) {
        TraceConnection("send would block");
      }
      if (mode == BluetoothPacketSendMode::QUEUED) {
        m_pendingPacket.assign(pdu.begin(), pdu.end());
        m_pendingDeadline = deadline;
        m_poll->Start(UV_READABLE | UV_WRITABLE | UV_DISCONNECT);
        return true;
      }
      return false;
    }
    FailConnection(sent < 0 ? ErrnoString("Bluetooth send failed")
                            : "Bluetooth send was truncated");
    return false;
  }

  void FlushPendingPacket() {
    if (m_pendingPacket.empty() || m_socket < 0) {
      return;
    }
    uint64_t generation;
    {
      std::scoped_lock lock{m_statusMutex};
      generation = m_sendGeneration;
    }
    wpi::util::scope_exit releaseSlot{[&] { ReleaseSendSlot(generation); }};
    auto pending = std::move(m_pendingPacket);
    m_pendingPacket.clear();
    auto poll = m_poll;
    poll->Start(UV_READABLE | UV_DISCONNECT);
    if (poll != m_poll) {
      return;
    }
    SendPdu(pending, BluetoothPacketSendMode::QUEUED, m_pendingDeadline);
  }

  bool SetConnecting(std::string_view text, bool pairing = false) {
    return UpdateConnectionStatus([&](auto& status) {
      status.connecting = true;
      status.connected = false;
      status.status = text;
      status.pairing = pairing;
      status.transport = BluetoothPacketTransport::NONE;
    });
  }

  template <typename F>
  bool UpdateConnectionStatus(F&& func) {
    uint64_t generation = m_connectGeneration;
    UpdateStatus(std::forward<F>(func));
    // Async::Send invokes callbacks inline when already on the loop.
    return generation == m_connectGeneration;
  }

  void SetRequestError(std::string_view error) {
    Trace("request rejected: {}", error);
    UpdateStatus([&](auto& status) {
      status.error = error;
      if (!status.connecting && !status.connected) {
        status.status = error;
      }
    });
  }

  void SetError(std::string_view error) {
    Trace("error: {}", error);
    UpdateStatus([&](auto& status) {
      status.error = error;
      status.status = error;
      status.connecting = false;
      status.pairing = false;
      status.connected = false;
      status.transport = BluetoothPacketTransport::NONE;
    });
  }

  void QueueStatus(const BluetoothLEPacketConnectionStatus& snapshot,
                   uint64_t sequence) {
    if (m_statusCallback) {
      m_exec->Send([weakSelf = weak_from_this(), snapshot, sequence] {
        auto self = weakSelf.lock();
        if (!self || self->m_shuttingDown ||
            sequence <= self->m_publishedStatusSequence) {
          return;
        }
        // Updates can enqueue out of order after releasing m_statusMutex.
        // Only the loop accesses the last published sequence.
        self->m_publishedStatusSequence = sequence;
        self->m_statusCallback(snapshot);
      });
    }
  }

  template <typename F>
  void UpdateStatus(F&& func) {
    uint64_t sequence;
    BluetoothLEPacketConnectionStatus snapshot;
    {
      std::scoped_lock lock{m_statusMutex};
      func(m_status);
      snapshot = m_status;
      sequence = ++m_statusSequence;
    }
    QueueStatus(snapshot, sequence);
  }

  const bool m_traceEnabled = [] {
    const char* value = std::getenv("WPI_BLUETOOTH_DEBUG");
    return value && std::string_view{value} == "1";
  }();
  uint64_t m_traceTxPackets = 0;
  uint64_t m_traceRxPackets = 0;
  uint64_t m_traceWouldBlock = 0;
  uint64_t m_traceIgnoredNotifications = 0;
  std::chrono::steady_clock::time_point m_traceSocketStart =
      std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point m_traceLastRx{};
  std::chrono::steady_clock::time_point m_traceLastSummary{};

  uv::Loop& m_loop;
  std::vector<uint8_t> m_pendingPacket;
  std::chrono::steady_clock::time_point m_pendingDeadline;
  PacketCallback m_packetCallback;
  StatusCallback m_statusCallback;
  std::shared_ptr<UvExecFunc> m_exec;
  // The newest connect/disconnect request wins, even if a loop-thread caller
  // runs it before an older request reaches the front of the async queue.
  std::atomic<uint64_t> m_requestGeneration{0};

  std::atomic_bool m_shuttingDown{false};
  mutable std::mutex m_statusMutex;
  // Sends are admitted only while the socket belongs to the newest request.
  uint64_t m_activeRequest = 0;
  // Reserve the send slot before dispatch to the loop. If the socket blocks,
  // a queued packet keeps that slot until the writable callback retries it.
  bool m_sendPending = false;
  // Closing a socket invalidates its sends, including during L2CAP fallback
  // when the replacement socket still belongs to the same connect request.
  uint64_t m_sendGeneration = 0;
  BluetoothLEPacketConnectionStatus m_status;
  uint64_t m_statusSequence = 0;
  uint64_t m_publishedStatusSequence = 0;
  BluetoothLEPacketClientConfig m_config;

  std::shared_ptr<uv::Poll> m_poll;
  std::shared_ptr<uv::Timer> m_connectTimer;
  std::shared_ptr<uv::Timer> m_socketRetryTimer;
  int m_socket = -1;
  bdaddr_t m_remoteAddress{};
  BluetoothPacketTransport m_activeTransport = BluetoothPacketTransport::NONE;
  bool m_gattBlueZDisconnectPending = false;
  bool m_gattBlueZDisconnectAttempted = false;
  bool m_gattSocketRetryAttempted = false;
  bool m_l2capEnosys = false;
  bool m_linkRetryAttempted = false;
  // A retry may finish after disconnect. Its captured generation must still
  // match before the loop opens another socket.
  uint64_t m_connectGeneration = 0;

  std::optional<GattUuids> m_gattUuids;
  GattDiscoveryState m_gattState = GattDiscoveryState::IDLE;
  uint16_t m_gattRequestedMtu = DEFAULT_ATT_MTU;
  uint16_t m_gattMtu = DEFAULT_ATT_MTU;
  uint16_t m_gattServiceStartHandle = 0;
  uint16_t m_gattServiceEndHandle = 0;
  uint16_t m_gattControlValueHandle = 0;
  uint16_t m_gattStatusDeclarationHandle = 0;
  uint16_t m_gattStatusValueHandle = 0;
  uint16_t m_gattStatusCccdHandle = 0;
  uint16_t m_gattSearchStartHandle = 0;
  uint16_t m_gattDescriptorEndHandle = 0;
  std::vector<GattCharacteristicInfo> m_gattCharacteristics;
};

std::shared_ptr<BluetoothLEPacketClient> BluetoothLEPacketClient::Create(
    wpi::net::uv::Loop& loop, PacketCallback packetCallback,
    StatusCallback statusCallback) {
  auto impl =
      Impl::Create(loop, std::move(packetCallback), std::move(statusCallback));
  if (!impl) {
    return nullptr;
  }
  return std::shared_ptr<BluetoothLEPacketClient>(
      new BluetoothLEPacketClient{std::move(impl)});
}

BluetoothLEPacketClient::BluetoothLEPacketClient(std::shared_ptr<Impl> impl)
    : m_impl{std::move(impl)} {}

BluetoothLEPacketClient::~BluetoothLEPacketClient() {
  if (m_impl) {
    m_impl->Shutdown();
  }
}

bool BluetoothLEPacketClient::IsPairingSupported() {
  return true;
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout) {
  return ScanDevices(timeout, {});
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout, std::string_view stopOnTarget) {
  return linuxbluetooth::ScanBlueZDevices(timeout, stopOnTarget);
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout, std::string_view target,
    BluetoothAddressType type) {
  return linuxbluetooth::ScanBlueZDevices(timeout, target, type);
}

BluetoothLEPairingResult BluetoothLEPacketClient::PairDevice(
    std::string_view target, BluetoothAddressType type) {
  return linuxbluetooth::PairBlueZDevice(target, true, {}, {}, type);
}

BluetoothLEPairingResult BluetoothLEPacketClient::PairDevice(
    std::string_view target) {
  return linuxbluetooth::PairBlueZDevice(target, true);
}

std::string BluetoothLEPacketClient::UnpairDevice(std::string_view target,
                                                  BluetoothAddressType type) {
  return linuxbluetooth::UnpairBlueZDevice(target, type);
}

bool BluetoothLEPacketClient::Connect(BluetoothLEPacketClientConfig config) {
  return m_impl->Connect(std::move(config));
}

void BluetoothLEPacketClient::Disconnect(std::string_view reason) {
  m_impl->Disconnect(reason);
}

bool BluetoothLEPacketClient::Send(std::span<const uint8_t> packet,
                                   BluetoothPacketSendMode mode) {
  return m_impl->Send(packet, mode);
}

bool BluetoothLEPacketClient::SendQueuedUntil(
    std::span<const uint8_t> packet,
    std::chrono::steady_clock::time_point deadline) {
  return m_impl->Send(packet, BluetoothPacketSendMode::QUEUED, deadline);
}

BluetoothLEPacketConnectionStatus BluetoothLEPacketClient::GetStatus() const {
  return m_impl->GetStatus();
}
