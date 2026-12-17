// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/BluetoothLEPacketClient.hpp"

#include <fcntl.h>
#include <poll.h>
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
#include <deque>
#include <format>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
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

    if (!wpi::util::isHexDigit(uuid[pos]) ||
        !wpi::util::isHexDigit(uuid[pos + 1])) {
      return false;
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

using Uuid = std::array<uint8_t, 16>;

struct GattUuids {
  std::array<uint8_t, 16> service;
  std::array<uint8_t, 16> control;
  std::array<uint8_t, 16> status;
  std::optional<Uuid> metadata;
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

Uuid ExpandUuid(uint16_t value) {
  Uuid uuid{0xfb, 0x34, 0x9b, 0x5f, 0x80, 0, 0, 0x80,
            0,    0x10, 0,    0,    0,    0, 0, 0};
  wpi::util::support::endian::write16le(uuid.data() + 12, value);
  return uuid;
}

Uuid ReadUuid(std::span<const uint8_t> value) {
  if (value.size() == 2) {
    return ExpandUuid(wpi::util::support::endian::read16le(value.data()));
  }
  Uuid uuid;
  std::copy_n(value.begin(), uuid.size(), uuid.begin());
  return uuid;
}

std::optional<bool> SocketEncryption(int fd) {
  bt_security security{};
  socklen_t len = sizeof(security);
  if (::getsockopt(fd, WPI_SOL_BLUETOOTH, WPI_BT_SECURITY, &security, &len) <
          0 ||
      len < sizeof(security)) {
    return std::nullopt;
  }
  return security.level >= WPI_BT_SECURITY_MEDIUM && security.key_size > 0;
}

bool IsEncrypted(int fd) {
  return SocketEncryption(fd).value_or(false);
}

std::string LocalAddress(int fd) {
  sockaddr_l2 local{};
  socklen_t len = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &len) < 0 ||
      len < sizeof(local) || local.l2_family != WPI_AF_BLUETOOTH) {
    return {};
  }
  uint64_t address = 0;
  for (int i = 5; i >= 0; --i) {
    address = (address << 8) | local.l2_bdaddr.b[i];
  }
  return detail::FormatBluetoothAddress(address);
}

// SOL_L2CAP / L2CAP_CONNINFO from the Linux Bluetooth socket ABI.
std::optional<uint16_t> LinkHandle(int fd) {
  struct {
    uint16_t handle;
    uint8_t deviceClass[3];
  } info{};
  socklen_t length = sizeof(info);
  if (::getsockopt(fd, 6, 2, &info, &length) < 0 ||
      length < sizeof(info.handle)) {
    return std::nullopt;
  }
  return info.handle;
}

bool SocketAlive(int fd) {
  pollfd state{fd, POLLIN, 0};
  return ::poll(&state, 1, 0) >= 0 &&
         !(state.revents & (POLLHUP | POLLERR | POLLNVAL));
}

enum class SocketRetry { GATT_ENOMEM, LINK_ENOSYS, DISCOVERY_RESET };

enum class GattDiscoveryState {
  IDLE,
  WAIT_MTU_RESPONSE,
  WAIT_SERVICE_RESPONSE,
  WAIT_CHARACTERISTIC_RESPONSE,
  WAIT_DESCRIPTOR_RESPONSE,
  WAIT_CCCD_WRITE_RESPONSE,
  WAIT_PSM_RESPONSE,
  OPENING_CHANNEL,
  CHANNEL_READY,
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
    case GattDiscoveryState::WAIT_PSM_RESPONSE:
      return "wait_psm";
    case GattDiscoveryState::OPENING_CHANNEL:
      return "opening_channel";
    case GattDiscoveryState::CHANNEL_READY:
      return "channel_ready";
    case GattDiscoveryState::CONNECTED:
      return "connected";
  }
  return "unknown";
}

struct GattCharacteristicInfo {
  uint16_t declarationHandle = 0;
  uint16_t valueHandle = 0;
  uint8_t properties = 0;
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
    bool discover =
        config.preferL2CAP && !config.gattPsmCharacteristicUuid.empty();
    if (config.preferL2CAP && config.psm > 255) {
      SetRequestError("Bluetooth LE PSM must be in the range 1 to 255");
      return false;
    }
    if (config.preferL2CAP && !discover && !config.psm) {
      SetRequestError("No Bluetooth L2CAP PSM configured");
      return false;
    }

    auto address = detail::ParseBluetoothAddress(config.address);
    if (!address) {
      SetRequestError("Bluetooth address must use the form AA:BB:CC:DD:EE:FF");
      return false;
    }
    auto uuids = ParseGattUuids(config);
    Uuid metadata;
    if (discover &&
        (config.psm || !uuids ||
         !ParseUuid128(config.gattPsmCharacteristicUuid, &metadata))) {
      SetRequestError(
          "SPSM discovery requires four GATT UUIDs and a zero numeric PSM");
      return false;
    }
    if (!config.preferL2CAP && !uuids) {
      SetRequestError("Bluetooth GATT UUIDs must use 128-bit UUID string form");
      return false;
    }

    if (discover) {
      uuids->metadata = metadata;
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
      tooLarge = packet.size() > m_config.maxPacketSize ||
                 (m_status.transport == BluetoothPacketTransport::GATT &&
                  packet.size() > m_sendCapacity);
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
    TraceEndpoint(m_socket);
    if (m_channelSocket >= 0) {
      TraceEndpoint(m_channelSocket);
    }
  }

  void TraceEndpoint(int fd) const {
    if (fd < 0) {
      return;
    }
    sockaddr_l2 local{};
    sockaddr_l2 peer{};
    socklen_t size = sizeof(local);
    int localError =
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &size) < 0
            ? errno
            : 0;
    size = sizeof(peer);
    int peerError =
        ::getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &size) < 0 ? errno
                                                                         : 0;
    // Do not query SO_ERROR here: reading it clears the pending socket error.
    Trace(
        "socket gen={} fd={} local_cid=0x{:04x} local_psm=0x{:04x} "
        "peer_cid=0x{:04x} peer_psm=0x{:04x} getsockname_errno={} "
        "getpeername_errno={}",
        m_connectGeneration, fd, HostToLe16(local.l2_cid),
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
    m_discoveryRetries = 0;
    m_remoteAddress = remoteAddress;
    m_localAddress = {};
    m_requireEncryption = config.pairOnConnect ||
                          m_protectedPeers.contains(
                              {*detail::ParseBluetoothAddress(config.address),
                               config.addressType});

    if (config.pairOnConnect) {
      if (!SetConnecting("Checking Bluetooth pairing")) {
        return;
      }
      // BlueZ dispatches agent requests while Pair waits for user input.
      // Keep that work off the loop and discard results from canceled attempts.
      std::thread{[weak = weak_from_this(), config, generation, request] {
        BluetoothLEDeviceInfo identity;
        std::string adapter;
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
            config.addressType, &identity, &adapter);
        if (auto self = weak.lock()) {
          self->m_exec->Send([self, identity = std::move(identity),
                              adapter = std::move(adapter), generation, request,
                              result = std::move(result)] {
            if (request != self->m_requestGeneration ||
                generation != self->m_connectGeneration) {
              return;
            }
            if (!result.paired) {
              self->FailConnection(result.error);
              return;
            }
            auto address = detail::ParseBluetoothAddress(identity.target);
            auto local = detail::ParseBluetoothAddress(adapter);
            if (!address || !local) {
              self->FailConnection("Missing paired Bluetooth identity");
              return;
            }
            {
              std::scoped_lock lock{self->m_statusMutex};
              self->m_config.address = self->m_status.targetAddress =
                  identity.target;
              self->m_config.addressType = self->m_status.addressType =
                  identity.addressType;
            }
            self->m_remoteAddress = ToBlueZAddress(*address);
            self->m_localAddress = ToBlueZAddress(*local);
            self->OpenPacketTransport(self->m_config, self->m_remoteAddress,
                                      generation);
          });
        }
      }}.detach();
      return;
    }
    OpenPacketTransport(config, remoteAddress, generation);
  }

  void OpenPacketTransport(const BluetoothLEPacketClientConfig& config,
                           const bdaddr_t& remoteAddress, uint64_t generation) {
    m_discoveryDeadline =
        std::chrono::steady_clock::now() + BLUETOOTH_CONNECT_TIMEOUT;
    if (config.preferL2CAP && config.gattPsmCharacteristicUuid.empty()) {
      ConnectL2CAPOnLoop(config, remoteAddress, generation);
    } else {
      ConnectGattOnLoop(config, remoteAddress, generation);
    }
  }

  bool DiscoveringPsm() const {
    return m_gattUuids && m_gattUuids->metadata.has_value();
  }

  void CloseChannel() {
    if (m_channelPoll) {
      m_channelPoll->Stop();
      m_channelPoll->Close();
      m_channelPoll.reset();
    }
    if (m_channelSocket >= 0) {
      ::close(std::exchange(m_channelSocket, -1));
    }
    m_linkHandle.reset();
  }

  void PacketFallback(std::string reason) {
    Trace("SPSM fallback gen={} cause={}", m_connectGeneration, reason);
    CloseChannel();
    m_channelError = std::move(reason);
    if (!SocketAlive(m_socket)) {
      FailConnection("Bluetooth ATT link lost");
      return;
    }
    if (!UpdateConnectionStatus([&](auto& status) {
          status.error = m_channelError;
          status.status = "L2CAP unavailable; connecting GATT";
        })) {
      return;
    }
    if (m_peerMtuExchanged) {
      BeginPacketSubscription();
    } else {
      RequestMtu();
    }
  }

  void CheckChannel() {
    int code = 0;
    socklen_t size = sizeof(code);
    if (::getsockopt(m_channelSocket, SOL_SOCKET, SO_ERROR, &code, &size) < 0) {
      code = errno;
    }
    if (code || !SocketAlive(m_channelSocket)) {
      PacketFallback(std::format("L2CAP setup failed: {}",
                                 code ? std::strerror(code) : "closed"));
      return;
    }
    if (!SocketAlive(m_socket) || LinkHandle(m_socket) != m_linkHandle ||
        LinkHandle(m_channelSocket) != m_linkHandle) {
      FailConnection("Bluetooth link changed during SPSM resolution");
      return;
    }
    if (m_requireEncryption && !IsEncrypted(m_channelSocket)) {
      FailConnection("Cannot verify L2CAP encryption");
      return;
    }
    // Drain pending indications before publishing a usable channel.
    auto poll = m_channelPoll;
    ReadGattPackets();
    if (poll != m_channelPoll || m_invalidated ||
        m_activeRequest != m_requestGeneration) {
      return;
    }
    poll->Start(UV_READABLE | UV_DISCONNECT);
    if (poll != m_channelPoll) {
      return;
    }
    m_gattState = GattDiscoveryState::CHANNEL_READY;
    m_activeTransport = BluetoothPacketTransport::L2CAP;
    StopConnectTimer();
    UpdateStatus([](auto& status) {
      status.connecting = false;
      status.connected = true;
      status.pairing = false;
      status.transport = BluetoothPacketTransport::L2CAP;
      status.status = "Connected (L2CAP)";
      status.error.clear();
    });
  }

  void OpenChannel(uint16_t psm) {
    Trace("SPSM read gen={} handle=0x{:04x} psm=0x{:04x}", m_connectGeneration,
          m_psmHandle, psm);
    if (!SetConnecting("Opening discovered Bluetooth L2CAP channel")) {
      return;
    }
    m_gattState = GattDiscoveryState::OPENING_CHANNEL;
    sockaddr_l2 local{};
    socklen_t len = sizeof(local);
    m_linkHandle = LinkHandle(m_socket);
    if (!m_linkHandle ||
        ::getsockname(m_socket, reinterpret_cast<sockaddr*>(&local), &len) <
            0 ||
        len < sizeof(local) || local.l2_family != WPI_AF_BLUETOOTH) {
      PacketFallback("Cannot verify ATT link identity");
      return;
    }
    local.l2_psm = local.l2_cid = 0;
    m_channelSocket =
        ::socket(WPI_AF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTOCOL_L2CAP);
    int fd = m_channelSocket;
    bt_security security{};
    security.level =
        m_requireEncryption ? WPI_BT_SECURITY_MEDIUM : WPI_BT_SECURITY_LOW;
    if (fd < 0 || SetCloseOnExecAndNonBlock(fd) < 0 ||
        ::setsockopt(fd, WPI_SOL_BLUETOOTH, WPI_BT_SECURITY, &security,
                     sizeof(security)) < 0 ||
        ::bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local)) < 0) {
      PacketFallback(ErrnoString("L2CAP setup failed"));
      return;
    }
    sockaddr_l2 remote{};
    remote.l2_family = WPI_AF_BLUETOOTH;
    remote.l2_bdaddr = m_remoteAddress;
    remote.l2_bdaddr_type = m_config.addressType == BluetoothAddressType::PUBLIC
                                ? WPI_BDADDR_LE_PUBLIC
                                : WPI_BDADDR_LE_RANDOM;
    remote.l2_psm = HostToLe16(psm);
    if (m_activeRequest != m_requestGeneration || !SocketAlive(m_socket) ||
        LinkHandle(m_socket) != m_linkHandle) {
      FailConnection("Bluetooth link lost after SPSM read");
      return;
    }
    int rc =
        ::connect(fd, reinterpret_cast<sockaddr*>(&remote), sizeof(remote));
    if (rc < 0 && errno != EINPROGRESS) {
      PacketFallback(ErrnoString("L2CAP connection refused"));
      return;
    }
    auto poll = m_channelPoll = uv::Poll::Create(m_loop, fd);
    if (!poll) {
      PacketFallback("Cannot poll Bluetooth L2CAP channel");
      return;
    }
    auto current = [weak = weak_from_this(), identity = std::weak_ptr{poll},
                    generation =
                        m_connectGeneration]() -> std::shared_ptr<Impl> {
      auto self = weak.lock();
      if (!self || generation != self->m_connectGeneration ||
          self->m_activeRequest != self->m_requestGeneration ||
          !self->m_channelPoll || self->m_channelPoll != identity.lock()) {
        return {};
      }
      return self;
    };
    poll->error.connect([current](uv::Error error) {
      if (auto self = current()) {
        if (self->IsConnecting()) {
          self->PacketFallback(
              std::format("L2CAP channel error: {}", error.str()));
        } else {
          self->FailConnection("Bluetooth L2CAP channel failed");
        }
      }
    });
    poll->pollEvent.connect([current](int events) {
      auto self = current();
      if (!self) {
        return;
      }
      if (self->IsConnecting()) {
        if (events & UV_DISCONNECT) {
          self->PacketFallback("L2CAP channel refused");
        } else if (events & UV_WRITABLE) {
          self->CheckChannel();
        }
        return;
      }
      if ((events & UV_WRITABLE) && !(events & UV_DISCONNECT)) {
        self->FlushPendingPacket();
      }
      if ((events & UV_READABLE) && current()) {
        self->ReadPackets();
      }
      if ((events & UV_DISCONNECT) && current()) {
        self->CloseOnLoop("Bluetooth channel closed");
      }
    });
    if (rc == 0) {
      CheckChannel();
    } else {
      poll->Start(UV_WRITABLE | UV_DISCONNECT);
    }
  }

  bool ConfigureBluetoothSocket(int fd, std::string_view transportName) {
    if (SetCloseOnExecAndNonBlock(fd) < 0) {
      SetError(ErrnoString("Failed to configure Bluetooth socket"));
      return false;
    }

    // A learned requirement must not trigger pairing during socket setup.
    // Recheck the bond before asking for encryption on the connected link.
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
    localAddr.l2_bdaddr = m_localAddress;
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
      if (self && poll && poll == self->m_poll &&
          self->m_activeRequest == self->m_requestGeneration) {
        self->HandlePollError(error);
      }
    });
    m_poll->pollEvent.connect([weakSelf, weakPoll](int events) {
      auto self = weakSelf.lock();
      auto poll = weakPoll.lock();
      if (!self || !poll || poll != self->m_poll ||
          self->m_activeRequest != self->m_requestGeneration) {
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
        if (!self->m_protocol.empty()) {
          self->FlushProtocol();
        } else if (self->IsConnecting()) {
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
        if (self->m_activeTransport == BluetoothPacketTransport::GATT ||
            self->m_channelSocket >= 0) {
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
    bool rediscover = cause == SocketRetry::DISCOVERY_RESET;
    if (rediscover ? m_discoveryRetries >= 2 : attempted) {
      return false;
    }
    auto timer = uv::Timer::Create(m_loop);
    if (!timer) {
      return false;
    }

    auto delay = retryLink ? LINK_RETRY_DELAY : GATT_SOCKET_RETRY_DELAY;
    if (rediscover) {
      // The previous channel may have closed just before the peer dropped
      // its physical link. Let that teardown finish before opening ATT.
      delay =
          ++m_discoveryRetries == 1 ? uv::Timer::Time{100} : LINK_RETRY_DELAY;
    } else {
      attempted = true;
    }
    Trace("scheduling {} retry gen={} delay_ms={}",
          rediscover  ? "fresh discovery"
          : retryLink ? "link ENOSYS"
                      : "GATT ENOMEM",
          m_connectGeneration, delay.count());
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
      if (self->DiscoveringPsm()) {
        self->ResetGattDiscovery();
        self->m_activeTransport = BluetoothPacketTransport::GATT;
        self->ConnectGattSocketOnLoop(self->m_config, self->m_remoteAddress,
                                      ++self->m_connectGeneration);
      } else if (retryLink) {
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
    if (DiscoveringPsm() &&
        (socketError == ENOSYS || socketError == ECONNABORTED ||
         socketError == ECONNRESET) &&
        StartSocketRetryOnLoop(SocketRetry::DISCOVERY_RESET)) {
      return;
    }
    if (DiscoveringPsm() && socketError == EBUSY) {
      FailConnection(
          "Bluetooth ATT is in use; disconnect the other client and retry");
      return;
    }
    if (std::exchange(m_l2capEnosys, false) && socketError == ENOSYS &&
        m_gattState == GattDiscoveryState::IDLE &&
        StartSocketRetryOnLoop(SocketRetry::LINK_ENOSYS)) {
      return;
    }
    if (!DiscoveringPsm() && socketError == EBUSY &&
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
    CloseChannel();
    m_protocol.clear();
    m_lastRequest.clear();
    m_securityRetried = false;
    m_invalidated = false;
    m_pendingPacket.clear();
    {
      std::scoped_lock lock{m_statusMutex};
      // Invalidate both socket-buffered packets and sends waiting for the loop.
      ++m_sendGeneration;
      m_sendPending = false;
    }
    StopConnectTimer();
    if (m_protocolTimer) {
      m_protocolTimer->Close();
      m_protocolTimer.reset();
    }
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
    auto remaining = BLUETOOTH_CONNECT_TIMEOUT;
    if (DiscoveringPsm()) {
      auto now = std::chrono::steady_clock::now();
      if (now >= m_discoveryDeadline) {
        FailConnection("Bluetooth discovery timed out");
        return false;
      }
      remaining = std::chrono::ceil<uv::Timer::Time>(m_discoveryDeadline - now);
    }
    m_connectTimer->Start(remaining);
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
    if (DiscoveringPsm() && IsConnecting() &&
        StartSocketRetryOnLoop(SocketRetry::DISCOVERY_RESET)) {
      return;
    }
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
    m_channelError.clear();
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
    if (m_requireEncryption && !IsEncrypted(m_socket)) {
      if (!m_config.pairOnConnect &&
          m_activeTransport == BluetoothPacketTransport::GATT) {
        RetryEncrypted();
      } else {
        FailConnection("Cannot verify Bluetooth socket encryption");
      }
      return;
    }
    if (m_requireEncryption) {
      RememberProtectedPeer();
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
    // LE credit-based channels encode the SDU length in two octets.
    std::vector<uint8_t> packet(
        std::min<size_t>(65535, m_config.maxPacketSize));
    while (generation == m_connectGeneration && m_socket >= 0 &&
           m_activeRequest == m_requestGeneration) {
      ssize_t received = ReceivePacket(
          m_channelSocket >= 0 ? m_channelSocket : m_socket, packet);
      if (received > 0) {
        if (m_invalidated) {
          return;
        }
        if (m_requireEncryption &&
            !IsEncrypted(m_channelSocket >= 0 ? m_channelSocket : m_socket)) {
          FailConnection("Lost Bluetooth L2CAP encryption");
          return;
        }
        TraceTraffic(true, received);
        UpdateStatus([](auto& status) { ++status.packetsReceived; });
        // A status callback may disconnect or replace the connection.
        if (generation != m_connectGeneration || m_shuttingDown ||
            m_activeRequest != m_requestGeneration) {
          return;
        }
        m_packetCallback({packet.data(), static_cast<size_t>(received)});
        continue;
      }

      if (received == 0) {
        if (DiscoveringPsm() && IsConnecting() &&
            StartSocketRetryOnLoop(SocketRetry::DISCOVERY_RESET)) {
          return;
        }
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
    m_psmHandle = 0;
    m_duplicatePsm = false;
    m_channelError.clear();
    m_discoverChanged = true;
    m_changedHandle = m_changedStart = m_changedEnd = 0;
    m_alternateWidth = false;
    m_requestOpcode = 0;
    m_gattRequestedMtu = DEFAULT_ATT_MTU;
    m_gattMtu = DEFAULT_ATT_MTU;
    m_peerMtuExchanged = false;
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
    auto message = m_channelError.empty()
                       ? std::string{error}
                       : std::format("{}; GATT: {}", m_channelError, error);
    ResetConnectionOnLoop();
    SetError(message);
  }

  // One outstanding client request, a peer response and an indication
  // confirmation can coexist on the fixed bearer. Never queue user data here.
  void FlushProtocol() {
    auto poll = m_poll;
    while (!m_protocol.empty()) {
      auto& pdu = m_protocol.front();
      ssize_t sent;
      do {
        sent = ::send(m_socket, pdu.data(), pdu.size(), MSG_NOSIGNAL);
      } while (sent < 0 && errno == EINTR);
      if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        // The setup deadline is stopped on readiness. Keep a separate
        // deadline for a blocked response or confirmation on a live bearer.
        if (!m_protocolTimer) {
          m_protocolTimer = uv::Timer::Create(m_loop);
          if (!m_protocolTimer) {
            FailConnection("Cannot time Bluetooth ATT reply");
            return;
          }
          m_protocolTimer->timeout.connect(
              [weak = weak_from_this(), generation = m_connectGeneration] {
                if (auto self = weak.lock();
                    self && generation == self->m_connectGeneration &&
                    !self->m_protocol.empty()) {
                  self->FailConnection("Bluetooth ATT reply timed out");
                }
              });
          m_protocolTimer->Start(uv::Timer::Time{30000});
        }
        poll->Start(UV_READABLE | UV_WRITABLE | UV_DISCONNECT);
        return;
      }
      if (sent != static_cast<ssize_t>(pdu.size())) {
        FailConnection(sent < 0 ? ErrnoString("Bluetooth GATT send failed")
                                : "Truncated ATT write");
        return;
      }
      Trace("ATT sent gen={} opcode=0x{:02x} bytes={}", m_connectGeneration,
            pdu[0], pdu.size());
      if (!(pdu[0] & 1) && pdu[0] != 0x1e) {
        m_lastRequest = pdu;
        m_requestOpcode = pdu[0];
        m_requestHandle =
            pdu[0] == 2 ? 0
                        : wpi::util::support::endian::read16le(pdu.data() + 1);
      }
      m_protocol.pop_front();
    }
    if (m_protocolTimer) {
      m_protocolTimer->Close();
      m_protocolTimer.reset();
    }
    if (m_invalidated) {
      FailConnection("Bluetooth GATT services or capacity changed; reconnect");
      return;
    }
    poll->Start(UV_READABLE | UV_DISCONNECT);
    if (poll == m_poll && !m_channelPoll) {
      FlushPendingPacket();
    }
  }

  void SendGattPdu(std::vector<uint8_t> pdu) {
    if (m_protocol.size() >= 3) {
      FailConnection("Bluetooth ATT peer exceeded outstanding request limit");
      return;
    }
    // Responses and confirmations may pass a blocked local request.
    // Preserve FIFO order among replies.
    auto pos = m_protocol.end();
    if ((pdu.front() & 1) || pdu.front() == 0x1e) {
      pos = std::find_if(m_protocol.begin(), pos, [](const auto& queued) {
        return !(queued.front() & 1) && queued.front() != 0x1e;
      });
    }
    m_protocol.insert(pos, std::move(pdu));
    FlushProtocol();
  }

  void StartGattDiscovery() {
    // A two-byte read and a single 128-bit declaration fit the default
    // bearer. Only packet GATT needs a larger MTU.
    if (DiscoveringPsm()) {
      SendGattFindServiceRequest();
    } else {
      RequestMtu();
    }
  }

  void FinishMtu() {
    if (DiscoveringPsm()) {
      BeginPacketSubscription();
    } else {
      SendGattFindServiceRequest();
    }
  }

  void RequestMtu() {
    if (!UpdateConnectionStatus([](auto& status) {
          status.status = "Negotiating Bluetooth GATT MTU";
          status.connecting = true;
          status.connected = false;
          status.transport = BluetoothPacketTransport::NONE;
        })) {
      return;
    }

    m_gattRequestedMtu = MAX_ATT_MTU;

    std::vector<uint8_t> request;
    request.push_back(ATT_OP_EXCHANGE_MTU_REQUEST);
    AppendLe16(&request, m_gattRequestedMtu);
    m_gattState = GattDiscoveryState::WAIT_MTU_RESPONSE;
    SendGattPdu(std::move(request));
  }

  void SendGattFindServiceRequest() {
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
    auto uuid = m_discoverChanged ? ExpandUuid(0x1801) : m_gattUuids->service;
    if (m_discoverChanged != m_alternateWidth) {
      AppendUuid16(&request,
                   wpi::util::support::endian::read16le(uuid.data() + 12));
    } else {
      request.insert(request.end(), uuid.begin(), uuid.end());
    }
    m_gattState = GattDiscoveryState::WAIT_SERVICE_RESPONSE;
    SendGattPdu(std::move(request));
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
    SendGattPdu(std::move(request));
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
    SendGattPdu(std::move(request));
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
    AppendLe16(&request, m_discoverChanged ? 2 : 1);
    m_gattState = GattDiscoveryState::WAIT_CCCD_WRITE_RESPONSE;
    SendGattPdu(std::move(request));
  }

  void DiscoverPacketService() {
    m_alternateWidth = false;
    m_discoverChanged = false;
    m_gattServiceStartHandle = m_gattServiceEndHandle = 0;
    m_gattStatusDeclarationHandle = m_gattStatusValueHandle =
        m_gattStatusCccdHandle = 0;
    m_gattCharacteristics.clear();
    SendGattFindServiceRequest();
  }

  // The setup deadline stays armed throughout bond lookup and encryption.
  // Never invoke Pair() in response to a peer error.
  void RetryEncrypted() {
    auto encrypted = SocketEncryption(m_socket);
    auto local = LocalAddress(m_socket);
    if (!encrypted || *encrypted || m_securityRetried || local.empty()) {
      FailConnection(
          "ATT insufficient encryption; no verified security upgrade "
          "available");
      return;
    }
    m_securityRetried = true;
    if (!SetConnecting("Checking Bluetooth bond for encryption")) {
      return;
    }
    std::thread{[weak = weak_from_this(), request = m_activeRequest,
                 generation = m_connectGeneration, config = m_config, local] {
      bool bonded = linuxbluetooth::HasBlueZBond(config.address,
                                                 config.addressType, local);
      if (auto self = weak.lock()) {
        self->m_exec->Send([self, request, generation, bonded, local] {
          if (self->m_requestGeneration != request ||
              self->m_connectGeneration != generation) {
            return;
          }
          if (!bonded || LocalAddress(self->m_socket) != local ||
              !SocketAlive(self->m_socket)) {
            self->FailConnection(
                "Cannot verify existing Bluetooth bond for encryption");
            return;
          }
          bt_security security{WPI_BT_SECURITY_MEDIUM, 0};
          if (::setsockopt(self->m_socket, WPI_SOL_BLUETOOTH, WPI_BT_SECURITY,
                           &security, sizeof(security)) < 0) {
            self->FailConnection(
                ErrnoString("Bluetooth encryption request failed"));
            return;
          }
          self->m_requireEncryption = true;
          self->WaitEncrypted();
        });
      }
    }}.detach();
  }

  void RememberProtectedPeer() {
    m_protectedPeers.emplace(*detail::ParseBluetoothAddress(m_config.address),
                             m_config.addressType);
  }

  void WaitEncrypted() {
    if (IsEncrypted(m_socket)) {
      RememberProtectedPeer();
      if (m_lastRequest.empty()) {
        StartGattDiscovery();
      } else {
        SendGattPdu(std::move(m_lastRequest));
      }
      return;
    }
    uv::Timer::SingleShot(m_loop, uv::Timer::Time{20},
                          [weak = weak_from_this(), request = m_activeRequest,
                           generation = m_connectGeneration] {
                            if (auto self = weak.lock();
                                self && self->m_requestGeneration == request &&
                                self->m_connectGeneration == generation) {
                              self->WaitEncrypted();
                            }
                          });
  }

  void HandleGattError(std::span<const uint8_t> pdu) {
    if (!m_requestOpcode ||
        (pdu.size() >= 2 && (pdu[1] & 0x7f) != m_requestOpcode)) {
      return;
    }
    if (pdu.size() != 5) {
      FailConnection("Malformed Bluetooth GATT error response");
      return;
    }

    uint8_t requestOpcode = pdu[1] & 0x7f;
    auto handle = wpi::util::support::endian::read16le(pdu.data() + 2);
    if (handle && handle != m_requestHandle) {
      // A range request can fail on any attribute in that range.
      if ((requestOpcode != ATT_OP_FIND_BY_TYPE_VALUE_REQUEST &&
           requestOpcode != ATT_OP_READ_BY_TYPE_REQUEST &&
           requestOpcode != ATT_OP_FIND_INFORMATION_REQUEST) ||
          handle < m_requestHandle ||
          handle >
              wpi::util::support::endian::read16le(m_lastRequest.data() + 3)) {
        return;
      }
    }
    m_requestOpcode = 0;
    uint8_t errorCode = pdu[4];
    Trace("ATT error gen={} request=0x{:02x} handle=0x{:04x} error=0x{:02x}",
          m_connectGeneration, requestOpcode,
          wpi::util::support::endian::read16le(pdu.data() + 2), errorCode);
    if (errorCode == 0x0f) {
      RetryEncrypted();
      return;
    }
    if (m_gattState == GattDiscoveryState::WAIT_MTU_RESPONSE &&
        requestOpcode == ATT_OP_EXCHANGE_MTU_REQUEST && errorCode == 6) {
      if (!m_peerMtuExchanged) {
        m_gattMtu = DEFAULT_ATT_MTU;
      }
      FinishMtu();
      return;
    }

    if (m_gattState == GattDiscoveryState::WAIT_SERVICE_RESPONSE &&
        errorCode == ATT_ERROR_ATTRIBUTE_NOT_FOUND) {
      auto& service = m_gattUuids->service;
      if (!m_alternateWidth &&
          (m_discoverChanged ||
           service == ExpandUuid(wpi::util::support::endian::read16le(
                          service.data() + 12)))) {
        m_alternateWidth = true;
        SendGattFindServiceRequest();
        return;
      }
      if (m_discoverChanged) {
        DiscoverPacketService();
        return;
      }
    }
    if (m_gattState == GattDiscoveryState::WAIT_PSM_RESPONSE &&
        errorCode != 0x05 && errorCode != 0x08 && errorCode != 0x0c &&
        errorCode != 0x0f && errorCode != 0x12) {
      PacketFallback(std::format("SPSM ATT read failed: 0x{:02x}", errorCode));
      return;
    }
    // A service can span several Read By Type replies. "Attribute Not Found"
    // on the next page ends the search so we can inspect the handles collected.
    if (m_gattState == GattDiscoveryState::WAIT_CHARACTERISTIC_RESPONSE &&
        requestOpcode == ATT_OP_READ_BY_TYPE_REQUEST &&
        errorCode == ATT_ERROR_ATTRIBUTE_NOT_FOUND) {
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

    FailConnection(
        std::format("Bluetooth GATT request 0x{:02x} handle 0x{:04x} failed "
                    "with ATT error 0x{:02x}",
                    requestOpcode, handle, errorCode));
  }

  void HandleGattMtuResponse(std::span<const uint8_t> pdu) {
    if (m_gattState != GattDiscoveryState::WAIT_MTU_RESPONSE) {
      return;
    }
    if (pdu.size() != 3) {
      FailConnection("Malformed Bluetooth GATT MTU response");
      return;
    }

    uint16_t serverMtu = wpi::util::support::endian::read16le(pdu.data() + 1);
    m_gattMtu = std::max<uint16_t>(
        DEFAULT_ATT_MTU, std::min<uint16_t>(m_gattRequestedMtu, serverMtu));
    if (m_peerMtuExchanged) {
      m_gattMtu = std::min(m_gattMtu, m_peerMtu);
    }
    Trace("GATT MTU gen={} requested={} server={} negotiated={}",
          m_connectGeneration, m_gattRequestedMtu, serverMtu, m_gattMtu);
    FinishMtu();
  }

  void HandleGattServiceResponse(std::span<const uint8_t> pdu) {
    if (m_gattState != GattDiscoveryState::WAIT_SERVICE_RESPONSE) {
      return;
    }
    if (pdu.size() < 5 || ((pdu.size() - 1) % 4) != 0) {
      FailConnection("Malformed Bluetooth GATT service response");
      return;
    }

    uint16_t previousEnd = 0;
    for (size_t i = 1; i < pdu.size(); i += 4) {
      auto start = wpi::util::support::endian::read16le(pdu.data() + i);
      auto end = wpi::util::support::endian::read16le(pdu.data() + i + 2);
      if (start <= previousEnd || start > end) {
        FailConnection("Invalid Bluetooth GATT service ranges");
        return;
      }
      previousEnd = end;
    }
    m_gattServiceStartHandle =
        wpi::util::support::endian::read16le(pdu.data() + 1);
    m_gattServiceEndHandle =
        wpi::util::support::endian::read16le(pdu.data() + 3);
    // A declaration-only Generic Attribute service has no Service Changed.
    // Zero and reversed ranges were rejected while validating the page.
    if (m_gattServiceStartHandle == m_gattServiceEndHandle) {
      if (m_discoverChanged) {
        DiscoverPacketService();
        return;
      }
      FailConnection("Bluetooth GATT service has an invalid handle range");
      return;
    }

    if (m_discoverChanged) {
      m_changedStart = m_gattServiceStartHandle;
      m_changedEnd = m_gattServiceEndHandle;
    }
    m_gattSearchStartHandle = m_gattServiceStartHandle + 1;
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
    if ((entryLength != 7 && entryLength != 21) || pdu.size() == 2 ||
        ((pdu.size() - 2) % entryLength) != 0) {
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
      characteristic.properties = pdu[offset + 2];
      characteristic.uuid128 =
          ReadUuid(pdu.subspan(offset + 5, entryLength - 5));
      auto decl = characteristic.declarationHandle;
      auto value = characteristic.valueHandle;
      if (decl < m_gattSearchStartHandle || value <= decl ||
          value > m_gattServiceEndHandle ||
          (!m_gattCharacteristics.empty() &&
           decl <= m_gattCharacteristics.back().valueHandle)) {
        FailConnection("Bluetooth GATT characteristic has an invalid handle");
        return;
      }
      if (m_discoverChanged) {
        if (characteristic.uuid128 == ExpandUuid(0x2a05) &&
            (characteristic.properties & 0x20)) {
          m_changedHandle = m_gattStatusValueHandle = value;
          m_gattStatusDeclarationHandle = decl;
        }
      } else {
        if (m_gattUuids->metadata == characteristic.uuid128) {
          if (m_psmHandle || !(characteristic.properties & 2)) {
            m_duplicatePsm = true;
          }
          m_psmHandle = value;
        }
        if (!m_gattControlValueHandle &&
            characteristic.uuid128 == m_gattUuids->control &&
            (characteristic.properties & 4)) {
          m_gattControlValueHandle = value;
        }
        if (!m_gattStatusValueHandle &&
            characteristic.uuid128 == m_gattUuids->status &&
            (characteristic.properties & 0x10)) {
          m_gattStatusDeclarationHandle = decl;
          m_gattStatusValueHandle = value;
        }
      }

      lastDeclarationHandle = characteristic.declarationHandle;
      m_gattCharacteristics.emplace_back(characteristic);
    }

    // GATT 4.6.1 allows stopping after finding the desired characteristics.
    // No subsequent declaration can precede or share this final value.
    if (m_gattCharacteristics.back().valueHandle == m_gattServiceEndHandle) {
      FinishGattCharacteristicDiscovery();
      return;
    }

    m_gattSearchStartHandle = lastDeclarationHandle + 1;
    SendGattReadCharacteristicsRequest();
  }

  void FinishGattCharacteristicDiscovery() {
    if (m_discoverChanged && !m_changedHandle) {
      DiscoverPacketService();
      return;
    }
    if (!m_discoverChanged && DiscoveringPsm()) {
      if (!m_psmHandle || m_duplicatePsm) {
        PacketFallback("Missing, ambiguous or unreadable SPSM");
        return;
      }
      if (!SetConnecting("Reading Bluetooth SPSM")) {
        return;
      }
      m_gattState = GattDiscoveryState::WAIT_PSM_RESPONSE;
      std::vector<uint8_t> request{0x0a};
      AppendLe16(&request, m_psmHandle);
      SendGattPdu(std::move(request));
      return;
    }
    BeginPacketSubscription();
  }

  bool CheckGattCapacity() {
    if (GattCapacity() >= m_config.minReceivePacketSize) {
      return true;
    }
    FailConnection(
        std::format("Bluetooth GATT MTU supports {} bytes; {} required",
                    GattCapacity(), m_config.minReceivePacketSize));
    return false;
  }

  void BeginPacketSubscription() {
    if (!m_discoverChanged) {
      if (!CheckGattCapacity()) {
        return;
      }
      if (!m_gattControlValueHandle || !m_gattStatusValueHandle) {
        FailConnection(
            "Bluetooth GATT requires Write Without Response and Notify");
        return;
      }
    }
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
    if (pdu.size() == 2 || (format != 0x01 && format != 0x02) ||
        ((pdu.size() - 2) % entryLength) != 0) {
      FailConnection("Malformed Bluetooth GATT descriptor entry");
      return;
    }

    uint16_t lastHandle = 0;
    for (size_t offset = 2; offset + entryLength <= pdu.size();
         offset += entryLength) {
      uint16_t handle =
          wpi::util::support::endian::read16le(pdu.data() + offset);
      if (handle < m_gattSearchStartHandle || handle <= lastHandle ||
          handle > m_gattDescriptorEndHandle) {
        FailConnection("Invalid Bluetooth GATT descriptor handle");
        return;
      }
      if (ReadUuid(pdu.subspan(offset + 2, entryLength - 2)) ==
          ExpandUuid(GATT_CLIENT_CHARACTERISTIC_CONFIG_UUID)) {
        if (m_gattStatusCccdHandle) {
          FailConnection("Duplicate Bluetooth GATT notification descriptor");
          return;
        }
        m_gattStatusCccdHandle = handle;
      }
      lastHandle = handle;
    }

    if (m_gattStatusCccdHandle) {
      SendGattWriteCccdRequest();
      return;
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
    if (m_gattState != GattDiscoveryState::WAIT_CCCD_WRITE_RESPONSE) {
      return;
    }

    if (pdu.size() != 1) {
      FailConnection("Malformed Bluetooth GATT write response");
      return;
    }
    m_requestOpcode = 0;
    if (m_discoverChanged) {
      DiscoverPacketService();
      return;
    }
    // A crossed peer exchange can shrink the MTU during the CCCD write.
    if (!CheckGattCapacity()) {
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
    UpdateStatus([&](auto& status) {
      m_sendCapacity = GattCapacity();
      status.connecting = false;
      status.pairing = false;
      status.connected = true;
      status.transport = BluetoothPacketTransport::GATT;
      status.status = "Connected (GATT)";
      status.error.clear();
    });
  }

  size_t GattCapacity() const { return detail::GattValueCapacity(m_gattMtu); }

  void HandleGattNotification(std::span<const uint8_t> pdu) {
    if (pdu.size() < 3) {
      return;
    }
    uint16_t handle = wpi::util::support::endian::read16le(pdu.data() + 1);
    if (!handle || (m_requireEncryption && !IsEncrypted(m_socket)) ||
        m_gattState != GattDiscoveryState::CONNECTED ||
        pdu.size() > GattCapacity() + 3 || handle != m_gattStatusValueHandle) {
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
    if (generation != m_connectGeneration || m_shuttingDown ||
        m_activeRequest != m_requestGeneration) {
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
    uint8_t opcode = pdu[0] & 0x7f;
    if ((opcode & 0x40) || m_invalidated) {
      return;
    }
    if (opcode == 0x1d) {
      if (pdu.size() >= 3 && (!m_requireEncryption || IsEncrypted(m_socket)) &&
          m_changedHandle &&
          wpi::util::support::endian::read16le(pdu.data() + 1) ==
              m_changedHandle) {
        // A malformed range cannot establish that our handles are safe.
        bool affected = true;
        if (pdu.size() == 7 && !m_discoverChanged && m_gattServiceStartHandle) {
          auto start = wpi::util::support::endian::read16le(pdu.data() + 3);
          auto end = wpi::util::support::endian::read16le(pdu.data() + 5);
          if (start && start <= end) {
            affected = (start <= m_gattServiceEndHandle &&
                        end >= m_gattServiceStartHandle) ||
                       (start <= m_changedEnd && end >= m_changedStart);
          }
        }
        if (affected) {
          m_invalidated = true;
          m_pendingPacket.clear();
          m_protocol.clear();
          std::scoped_lock lock{m_statusMutex};
          m_status.connected = false;
        }
      }
      SendGattPdu({0x1e});
      return;
    }
    if (opcode == ATT_OP_EXCHANGE_MTU_REQUEST && pdu.size() == 3) {
      if (m_peerMtuExchanged) {
        SendGattPdu({ATT_OP_ERROR_RESPONSE, pdu[0], 0, 0, 6});
        return;
      }
      m_peerMtuExchanged = true;
      auto mtu = wpi::util::support::endian::read16le(pdu.data() + 1);
      m_peerMtu = std::clamp(mtu, DEFAULT_ATT_MTU, MAX_ATT_MTU);
      // A crossed exchange must never increase a previously agreed limit.
      m_gattMtu = m_gattRequestedMtu == DEFAULT_ATT_MTU ||
                          m_gattState == GattDiscoveryState::WAIT_MTU_RESPONSE
                      ? m_peerMtu
                      : std::min(m_peerMtu, m_gattMtu);
      if (m_gattState == GattDiscoveryState::CONNECTED) {
        std::scoped_lock lock{m_statusMutex};
        m_sendCapacity = GattCapacity();
        if (m_sendCapacity < m_config.minReceivePacketSize ||
            m_pendingPacket.size() > m_gattMtu) {
          m_invalidated = true;
          m_pendingPacket.clear();
          m_status.connected = false;
        }
      }
      SendGattPdu({ATT_OP_EXCHANGE_MTU_RESPONSE,
                   static_cast<uint8_t>(MAX_ATT_MTU & 255),
                   static_cast<uint8_t>(MAX_ATT_MTU >> 8)});
      return;
    }
    if (opcode == 0x23) {
      if (pdu.size() > m_gattMtu) {
        return;
      }
      // Validate the entire list before publishing a single value.
      for (size_t i = 1; i < pdu.size();) {
        if (pdu.size() - i < 4) {
          return;
        }
        auto len = wpi::util::support::endian::read16le(pdu.data() + i + 2);
        if (len > 512 || len > pdu.size() - i - 4) {
          return;
        }
        i += 4 + len;
      }
      auto generation = m_connectGeneration;
      for (size_t i = 1; i < pdu.size() && generation == m_connectGeneration &&
                         !m_shuttingDown;) {
        auto len = wpi::util::support::endian::read16le(pdu.data() + i + 2);
        std::vector<uint8_t> single{ATT_OP_NOTIFICATION, pdu[i], pdu[i + 1]};
        single.insert(single.end(), pdu.begin() + i + 4,
                      pdu.begin() + i + 4 + len);
        HandleGattNotification(single);
        i += 4 + len;
      }
      return;
    }
    if (opcode == 0x1e) {
      return;
    }
    if ((opcode & 1) && m_requestOpcode && m_requireEncryption &&
        !IsEncrypted(m_socket)) {
      FailConnection("Lost Bluetooth ATT encryption");
      return;
    }
    if (!(opcode & 1)) {
      SendGattPdu({ATT_OP_ERROR_RESPONSE, pdu[0], 0, 0, 6});
      return;
    }
    if (opcode != ATT_OP_NOTIFICATION && opcode != ATT_OP_ERROR_RESPONSE) {
      if (!m_requestOpcode || opcode != m_requestOpcode + 1) {
        return;
      }
      m_requestOpcode = 0;
      // A reopened fixed bearer can inherit a larger MTU from another
      // process. Accept complete, validated discovery pages up to our receive
      // buffer before our exchange. Never infer an application MTU from them.
      bool inheritedPage = DiscoveringPsm() && !m_peerMtuExchanged &&
                           m_channelError.empty() &&
                           (opcode == ATT_OP_READ_BY_TYPE_RESPONSE ||
                            opcode == ATT_OP_FIND_BY_TYPE_VALUE_RESPONSE ||
                            opcode == ATT_OP_FIND_INFORMATION_RESPONSE);
      if (!inheritedPage && pdu.size() > m_gattMtu) {
        FailConnection("Bluetooth ATT response exceeds negotiated MTU");
        return;
      }
    }
    switch (opcode) {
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
      case 0x0b:
        if (m_gattState == GattDiscoveryState::WAIT_PSM_RESPONSE) {
          if (pdu.size() == 3 && pdu[1] >= 0x80 && pdu[2] == 0) {
            OpenChannel(pdu[1]);
          } else {
            PacketFallback("Invalid Bluetooth SPSM read");
          }
        }
        break;
      case ATT_OP_NOTIFICATION:
        HandleGattNotification(pdu);
        break;
      default:
        // Unsolicited response.
        break;
    }
  }

  void ReadGattPackets() {
    if (m_socket < 0) {
      return;
    }

    uint64_t generation = m_connectGeneration;
    std::array<uint8_t, MAX_ATT_MTU> pdu;
    while (generation == m_connectGeneration && m_socket >= 0 &&
           m_activeRequest == m_requestGeneration) {
      ssize_t received = ReceivePacket(m_socket, pdu);
      if (received > 0) {
        HandleGattPdu({pdu.data(), static_cast<size_t>(received)});
        continue;
      }

      if (received == 0) {
        if (DiscoveringPsm() && IsConnecting() &&
            StartSocketRetryOnLoop(SocketRetry::DISCOVERY_RESET)) {
          return;
        }
        CloseOnLoop("Bluetooth connection closed");
        return;
      }

      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return;
      }

      if (errno == EMSGSIZE) {
        continue;
      }
      if ((errno == ECONNRESET || errno == ECONNABORTED) && DiscoveringPsm() &&
          IsConnecting() &&
          StartSocketRetryOnLoop(SocketRetry::DISCOVERY_RESET)) {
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
    if (m_socket < 0 || !m_pendingPacket.empty() || m_invalidated) {
      return false;
    }

    std::vector<uint8_t> pdu;
    if (m_activeTransport == BluetoothPacketTransport::GATT) {
      if (m_gattState != GattDiscoveryState::CONNECTED ||
          m_gattControlValueHandle == 0) {
        return false;
      }
      if (packet.size() > GattCapacity()) {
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
        if (m_invalidated ||
            (m_requireEncryption &&
             !IsEncrypted(m_channelSocket >= 0 ? m_channelSocket : m_socket))) {
          return false;
        }
        if (!m_channelPoll && !m_protocol.empty()) {
          sent = -1;
          errno = EAGAIN;
        } else {
          sent = ::send(m_channelSocket >= 0 ? m_channelSocket : m_socket,
                        pdu.data(), pdu.size(), MSG_NOSIGNAL);
        }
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
        if (m_channelPoll) {
          m_channelPoll->Start(UV_READABLE | UV_WRITABLE | UV_DISCONNECT);
        } else {
          m_poll->Start(UV_READABLE | UV_WRITABLE | UV_DISCONNECT);
        }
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
    if (m_channelPoll) {
      m_channelPoll->Start(UV_READABLE | UV_DISCONNECT);
    } else {
      poll->Start(UV_READABLE | UV_DISCONNECT);
    }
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
    return generation == m_connectGeneration &&
           m_activeRequest == m_requestGeneration;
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
  size_t m_sendCapacity = 0;  // Guarded by m_statusMutex.
  // Closing a socket invalidates its sends, including during L2CAP fallback
  // when the replacement socket still belongs to the same connect request.
  uint64_t m_sendGeneration = 0;
  BluetoothLEPacketConnectionStatus m_status;
  uint64_t m_statusSequence = 0;
  uint64_t m_publishedStatusSequence = 0;
  BluetoothLEPacketClientConfig m_config;

  std::shared_ptr<uv::Poll> m_poll;
  std::shared_ptr<uv::Timer> m_connectTimer;
  std::shared_ptr<uv::Timer> m_protocolTimer;
  std::shared_ptr<uv::Timer> m_socketRetryTimer;
  std::shared_ptr<uv::Poll> m_channelPoll;
  int m_channelSocket = -1;
  std::optional<uint16_t> m_linkHandle;
  uint16_t m_psmHandle = 0;
  bool m_duplicatePsm = false;
  std::string m_channelError;
  std::chrono::steady_clock::time_point m_discoveryDeadline;
  unsigned m_discoveryRetries = 0;
  int m_socket = -1;
  bdaddr_t m_remoteAddress{};
  bdaddr_t m_localAddress{};
  // Preserve learned subscription requirements for this client's lifetime.
  std::set<std::pair<uint64_t, BluetoothAddressType>> m_protectedPeers;
  bool m_requireEncryption = false;
  bool m_securityRetried = false;
  std::vector<uint8_t> m_lastRequest;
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
  bool m_peerMtuExchanged = false;
  uint16_t m_peerMtu = DEFAULT_ATT_MTU;
  bool m_discoverChanged = false;
  bool m_alternateWidth = false;
  uint16_t m_changedStart = 0;
  uint16_t m_changedEnd = 0;
  uint16_t m_changedHandle = 0;
  std::deque<std::vector<uint8_t>> m_protocol;
  bool m_invalidated = false;
  uint8_t m_requestOpcode = 0;
  uint16_t m_requestHandle = 0;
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
