// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/halsim/xrp/HALSimXRP.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "wpi/gui/wpigui.hpp"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/halsim/xrp/XRPDeviceList.hpp"
#include "wpi/net/raw_uv_ostream.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/json.hpp"
#include "wpi/util/print.hpp"
#include "wpi/util/raw_ostream.hpp"

namespace uv = wpi::net::uv;

using namespace wpilibxrp;

namespace {

constexpr const char* XRP_GATT_PSM_CHARACTERISTIC_UUID =
    "7d2ea28d-f7bd-485d-9d6a-2c3f0b214a3f";
constexpr size_t MAX_BLUETOOTH_PACKET_SIZE = 512;
// Full sensor status plus a five-byte command acknowledgement must fit in one
// GATT notification.
constexpr size_t MAX_XRP_STATUS_PACKET_SIZE = 92;
constexpr size_t MAX_LATENCY_SEND_TIMES = 512;
constexpr auto COMMAND_ACK_TIMEOUT = std::chrono::seconds{5};
constexpr auto HANDOFF_TIMEOUT = std::chrono::seconds{4};
#ifdef _WIN32
// Windows can miss several consecutive one-second busy advertisements.
// Allow more time for the first report without extending a known handoff.
constexpr auto FIRST_ADVERTISEMENT_TIMEOUT = std::chrono::seconds{12};
#else
constexpr auto FIRST_ADVERTISEMENT_TIMEOUT = HANDOFF_TIMEOUT;
#endif
constexpr uint32_t INVALID_CONTROL_RX_AGE_US = UINT32_MAX;
constexpr const char* XRP_GATT_CONTROL_CHARACTERISTIC_UUID =
    "7d2ea28b-f7bd-485d-9d6a-2c3f0b214a3f";
constexpr const char* XRP_GATT_STATUS_CHARACTERISTIC_UUID =
    "7d2ea28c-f7bd-485d-9d6a-2c3f0b214a3f";
constexpr const char* XRP_BLUETOOTH_SETTINGS_FILE = "WPILibXRPBluetooth.json";
constexpr const char* XRP_BLUETOOTH_SETTINGS_ADDRESS_KEY = "address";
constexpr const char* XRP_BLUETOOTH_SETTINGS_ADDRESS_TYPE_KEY = "addressType";
constexpr const char* XRP_BLUETOOTH_SETTINGS_NAME_KEY = "name";
constexpr const char* XRP_BLUETOOTH_SETTINGS_LABEL_KEY = "clientLabel";

struct SavedBluetoothTarget {
  std::string address;
  std::string name;
  std::string clientLabel;
  XRPBluetoothAddressType addressType = XRPBluetoothAddressType::RANDOM;
};

struct TimingEcho {
  uint16_t lastControlSeq = 0;
  uint32_t controlRxAgeUs = 0;
};

struct CommandAck {
  uint16_t controlSeq = 0;
  uint16_t controlFieldMask = 0;
  uint8_t result = COMMAND_ACK_REJECTED;
};

const char* AddressTypeToString(XRPBluetoothAddressType type) {
  return type == XRPBluetoothAddressType::PUBLIC ? "public" : "random";
}

XRPBluetoothAddressType ParseAddressType(std::string_view type) {
  if (type == "public" || type == "PUBLIC" || type == "Public") {
    return XRPBluetoothAddressType::PUBLIC;
  }
  return XRPBluetoothAddressType::RANDOM;
}

std::string GetBluetoothSettingsPath() {
  std::string dir = wpi::gui::GetPlatformSaveFileDir();
  if (dir.empty()) {
    return {};
  }
  return dir + XRP_BLUETOOTH_SETTINGS_FILE;
}

std::optional<SavedBluetoothTarget> LoadBluetoothTarget(
    const std::string& path) {
  if (path.empty()) {
    return std::nullopt;
  }

  auto fileBuffer = wpi::util::MemoryBuffer::GetFile(path);
  if (!fileBuffer) {
    return std::nullopt;
  }

  auto buffer = fileBuffer.value()->GetCharBuffer();
  auto parsed = wpi::util::json::parse({buffer.data(), buffer.size()});
  if (!parsed || !parsed->is_object()) {
    return std::nullopt;
  }

  const auto* address = parsed->lookup(XRP_BLUETOOTH_SETTINGS_ADDRESS_KEY);
  if (address == nullptr || !address->is_string()) {
    return std::nullopt;
  }

  SavedBluetoothTarget target;
  target.address = address->get_string();
  const auto* label = parsed->lookup(XRP_BLUETOOTH_SETTINGS_LABEL_KEY);
  if (label && label->is_string() && IsValidClientLabel(label->get_string())) {
    target.clientLabel = label->get_string();
  }

  const auto* name = parsed->lookup(XRP_BLUETOOTH_SETTINGS_NAME_KEY);
  if (name != nullptr && name->is_string()) {
    target.name = name->get_string();
  }

  const auto* addressType =
      parsed->lookup(XRP_BLUETOOTH_SETTINGS_ADDRESS_TYPE_KEY);
  if (addressType != nullptr && addressType->is_string()) {
    target.addressType = ParseAddressType(addressType->get_string());
  }

  return target;
}

void SaveBluetoothTarget(const std::string& path, std::string_view address,
                         XRPBluetoothAddressType addressType,
                         std::string_view name, std::string_view clientLabel) {
  if (path.empty()) {
    return;
  }

  std::error_code ec;
  fs::create_directories(fs::path{path}.parent_path(), ec);
  if (ec) {
    wpi::util::print(stderr,
                     "Failed to create HALSim XRP Bluetooth settings "
                     "directory: {}\n",
                     ec.message());
    return;
  }

  wpi::util::raw_fd_ostream os{path, ec};
  if (ec) {
    wpi::util::print(stderr, "Failed to save HALSim XRP Bluetooth target: {}\n",
                     ec.message());
    return;
  }

  wpi::util::json settings;
  settings[XRP_BLUETOOTH_SETTINGS_ADDRESS_KEY] = std::string{address};
  settings[XRP_BLUETOOTH_SETTINGS_NAME_KEY] = std::string{name};
  settings[XRP_BLUETOOTH_SETTINGS_LABEL_KEY] = std::string{clientLabel};
  settings[XRP_BLUETOOTH_SETTINGS_ADDRESS_TYPE_KEY] =
      AddressTypeToString(addressType);
  settings.marshal(os, true, 2);
  os << '\n';
}

uint16_t ReadUint16BE(std::span<const uint8_t> data) {
  return static_cast<uint16_t>(data[0] << 8) | data[1];
}

bool SkipField(std::span<const uint8_t>* packet, size_t size) {
  if (packet->size() < size) {
    return false;
  }
  *packet = packet->subspan(size);
  return true;
}

std::optional<TimingEcho> ReadTimingEcho(std::span<const uint8_t> packet) {
  if (packet.size() < PACKET_HEADER_SIZE) {
    return std::nullopt;
  }

  uint16_t fieldMask = ReadUint16BE(packet.subspan(3, 2));
  if ((fieldMask & ~STATUS_ALL_FIELDS) != 0 ||
      (fieldMask & STATUS_TIMING) == 0) {
    return std::nullopt;
  }

  packet = packet.subspan(PACKET_HEADER_SIZE);
  for (int encoder = 0; encoder < 4; encoder++) {
    if ((fieldMask & (STATUS_QUADRATURE_ENCODER_0 << encoder)) != 0 &&
        !SkipField(&packet, 8)) {
      return std::nullopt;
    }
  }

  if ((fieldMask & STATUS_DIO) != 0 && !SkipField(&packet, 2)) {
    return std::nullopt;
  }
  if ((fieldMask & STATUS_GYRO) != 0 && !SkipField(&packet, 24)) {
    return std::nullopt;
  }
  if ((fieldMask & STATUS_ACCEL) != 0 && !SkipField(&packet, 12)) {
    return std::nullopt;
  }
  for (int analog = 0; analog < 3; analog++) {
    if ((fieldMask & (STATUS_ANALOG_0 << analog)) != 0 &&
        !SkipField(&packet, 2)) {
      return std::nullopt;
    }
  }

  if ((fieldMask & STATUS_INPUT_VOLTAGE) != 0 && !SkipField(&packet, 2)) {
    return std::nullopt;
  }

  if (packet.size() < 4) {
    return std::nullopt;
  }

  uint16_t controlRxAge10Us = ReadUint16BE(packet.subspan(2, 2));
  uint32_t controlRxAgeUs = controlRxAge10Us == INVALID_CONTROL_RX_AGE_10_US
                                ? INVALID_CONTROL_RX_AGE_US
                                : controlRxAge10Us * CONTROL_RX_AGE_UNIT_US;

  return TimingEcho{ReadUint16BE(packet.subspan(0, 2)), controlRxAgeUs};
}

std::optional<CommandAck> ReadCommandAck(std::span<const uint8_t> packet) {
  if (packet.size() < PACKET_HEADER_SIZE + 5) {
    return std::nullopt;
  }

  uint16_t fieldMask = ReadUint16BE(packet.subspan(3, 2));
  if ((fieldMask & STATUS_COMMAND_ACK) == 0) {
    return std::nullopt;
  }

  // ParsePacket validates the full payload; the ACK is the last status field.
  packet = packet.last(5);
  return CommandAck{ReadUint16BE(packet.subspan(0, 2)),
                    ReadUint16BE(packet.subspan(2, 2)), packet[4]};
}

}  // namespace

HALSimXRP::HALSimXRP(wpi::net::uv::Loop& loop) : m_loop(loop) {
  m_loop.error.connect([](uv::Error err) {
    wpi::util::print(stderr, "HALSim XRP Client libuv Error: {}\n", err.str());
  });

  m_exec = UvExecFunc::Create(m_loop);
  if (m_exec) {
    m_exec->wakeup.connect([](auto func) { func(); });
  }
}

HALSimXRP::~HALSimXRP() {
  HALSIM_CancelSimPeriodicAfterCallback(m_simPeriodicAfterCallback);
  CompletePendingCommand(false);
}

bool HALSimXRP::Initialize() {
  if (!m_exec) {
    return false;
  }

  auto weakSelf = weak_from_this();
  m_bluetoothClient = wpi::net::BluetoothLEPacketClient::Create(
      m_loop,
      [weakSelf](std::span<const uint8_t> packet) {
        if (auto self = weakSelf.lock()) {
          self->ParsePacket(packet);
        }
      },
      [weakSelf](const wpi::net::BluetoothLEPacketConnectionStatus& status) {
        if (auto self = weakSelf.lock()) {
          bool opened = status.connected && !self->m_connectedAt;
          if (!status.connected) {
            self->m_labelPending = false;
            self->m_connectedAt.reset();
            self->m_xrp.ResetStatusPacketSequence();
            self->m_controlPacketSendTimes.clear();
            self->m_controlPacketSendOrder.clear();
            self->m_haveLastLatencyControlSeq = false;
            self->CompletePendingCommand(false);
          } else if (!self->m_connectedAt) {
            self->m_connectedAt = std::chrono::steady_clock::now();
            self->m_startupGate = {};
          }
          {
            std::scoped_lock lock(self->m_statusMutex);
            self->m_status = status;
          }
          if (opened) {
            self->m_labelPending = true;
            self->m_exec->Send([self] { self->SendClientLabelOnLoop(); });
          }
        }
      });
  if (!m_bluetoothClient) {
    return false;
  }

  const char* address = std::getenv("HALSIMXRP_BT_ADDRESS");
  if (address == nullptr) {
    address = std::getenv("HALSIMXRP_BLUETOOTH_ADDRESS");
  }
  bool addressFromEnv = address != nullptr;
  if (address != nullptr) {
    m_targetAddress = address;
  }

  const char* addressType = std::getenv("HALSIMXRP_BT_ADDRESS_TYPE");
  bool addressTypeFromEnv = addressType != nullptr;
  if (addressType != nullptr) {
    m_targetAddressType = ParseAddressType(addressType);
  }

  m_settingsPath = GetBluetoothSettingsPath();
  if (auto savedTarget = LoadBluetoothTarget(m_settingsPath)) {
    m_status.clientLabel = std::move(savedTarget->clientLabel);
    if (!addressFromEnv && !savedTarget->address.empty()) {
      m_targetAddress = std::move(savedTarget->address);
      m_targetName = std::move(savedTarget->name);
      if (!addressTypeFromEnv) {
        m_targetAddressType = savedTarget->addressType;
      }
    }
  }

  {
    std::scoped_lock lock(m_statusMutex);
    m_status = m_bluetoothClient->GetStatus();
    m_status.targetAddress = m_targetAddress;
    m_status.targetName = m_targetName;
    m_status.targetConfigured = !m_targetAddress.empty();
    m_status.addressType = m_targetAddressType;
    if (m_status.supported) {
      if (m_status.targetConfigured && !addressFromEnv) {
        m_status.checkingAvailability = true;
        m_status.connecting = true;
        m_status.status = "Checking XRP availability";
      } else {
        m_status.status = m_status.targetConfigured
                              ? "Ready to connect"
                              : "Waiting for Bluetooth address";
      }
    } else if (m_status.status.empty()) {
      m_status.status = "Bluetooth transport is unsupported on this platform";
    }
  }

#ifdef __linux__
  std::puts(
      "HALSimXRP Bluetooth transport: GATT-discovered LE L2CAP with GATT "
      "fallback");
#else
  std::puts("HALSimXRP Bluetooth transport: GATT");
#endif
  if (!m_targetAddress.empty()) {
    if (m_targetName.empty()) {
      wpi::util::println("HALSimXRP Bluetooth target: {} ({})", m_targetAddress,
                         AddressTypeToString(m_targetAddressType));
    } else {
      wpi::util::println("HALSimXRP Bluetooth target: {} ({}, {})",
                         m_targetName, m_targetAddress,
                         AddressTypeToString(m_targetAddressType));
    }
  } else {
    wpi::util::println(
        "Set HALSIMXRP_BT_ADDRESS or use the XRP Bluetooth window in the "
        "simulator GUI.");
  }

  return true;
}

void HALSimXRP::Start() {
  if (m_simPeriodicAfterCallback != 0) {
    return;
  }
  m_simPeriodicAfterCallback = HALSIM_RegisterSimPeriodicAfterCallback(
      [](void* param) {
        if (auto self =
                static_cast<HALSimXRP*>(param)->weak_from_this().lock()) {
          // Sample this robot cycle now. Assign sequence numbers on the
          // loop so controls and device commands stay ordered.
          self->m_exec->Send([self, control = XRP::ReadHALOutputs()] {
            self->SendStateToXRP(control);
          });
        }
      },
      this);

  auto status = GetConnectionStatus();
  if (status.checkingAvailability) {
    QueueAvailabilityCheck();
  } else if (status.targetConfigured && status.supported) {
    // An explicit environment target bypasses availability discovery.
    ConnectDirect(std::move(status.targetAddress), status.addressType,
                  std::move(status.targetName));
  }

  std::puts("HALSimXRP Initialized");
}

void HALSimXRP::QueueAvailabilityCheck() {
  uint64_t id;
  {
    std::scoped_lock lock(m_statusMutex);
    id = ++m_availabilityId;
    m_handoffDeadline = std::chrono::steady_clock::now() + HANDOFF_TIMEOUT;
    m_status.checkingAvailability = true;
    m_status.connecting = true;
    if (m_status.startupBusyData.empty()) {
      m_status.status = "Checking XRP availability";
    } else {
      m_status.error = "Checking whether the other computer disconnected.";
    }
  }
  m_exec->Send(
      [self = shared_from_this(), id] { self->CheckAvailabilityOnLoop(id); });
}

std::chrono::milliseconds HALSimXRP::GetAvailabilityScanTimeout() const {
  if (m_status.startupBusyData.empty()) {
    return FIRST_ADVERTISEMENT_TIMEOUT;
  }
  return std::chrono::ceil<std::chrono::milliseconds>(
      m_handoffDeadline - std::chrono::steady_clock::now());
}

void HALSimXRP::CheckAvailabilityOnLoop(uint64_t id) {
  std::chrono::milliseconds timeout;
  std::string address;
  XRPBluetoothAddressType type;
  {
    std::scoped_lock lock(m_statusMutex);
    if (!m_status.checkingAvailability || id != m_availabilityId) {
      return;
    }
    address = m_targetAddress;
    type = m_targetAddressType;
    timeout = GetAvailabilityScanTimeout();
  }
  if (timeout.count() <= 0) {
    FinishAvailabilityCheck(id, {});
    return;
  }
  // Like a manual scan, discovery must not block simulation or shutdown.
  auto weak = weak_from_this();
  std::thread{[weak, id, exec = std::weak_ptr{m_exec},
               address = std::move(address), type, timeout] {
    auto scan =
        wpi::net::BluetoothLEPacketClient::ScanDevices(timeout, address, type);
    if (auto handle = exec.lock()) {
      handle->Send([weak, id, scan = std::move(scan)] {
        if (auto self = weak.lock()) {
          self->FinishAvailabilityCheck(id, scan);
        }
      });
    }
  }}.detach();

  // Platform setup and teardown can outlast the requested radio scan.
  // Rechecks share the handoff deadline, which may be earlier than the
  // first scan's deadline.
  uv::Timer::SingleShot(m_loop, timeout + std::chrono::milliseconds{250},
                        [weak, id] {
                          if (auto self = weak.lock()) {
                            self->FinishAvailabilityCheck(id, {});
                          }
                        });
}

void HALSimXRP::FinishAvailabilityCheck(
    uint64_t id, const wpi::net::BluetoothLEDeviceScanResult& scan) {
  std::string address;
  XRPBluetoothAddressType type;
  {
    std::scoped_lock lock(m_statusMutex);
    // A cancelled scan or its timer may outlive a subsequent Connect.
    if (!m_status.checkingAvailability || id != m_availabilityId) {
      return;
    }
    m_status.checkingAvailability = false;
    // A cached entry on another adapter cannot establish availability.
    auto matches = [&](const auto& device) {
      return device.addressType == m_targetAddressType &&
             wpi::util::equals_lower(device.target, m_targetAddress);
    };
    auto busy = std::ranges::find_if(scan.devices, [&](const auto& device) {
      return matches(device) && GetXRPBusyLabel(device);
    });
    if (scan.error.empty() && busy != scan.devices.end()) {
      m_status.startupBusyData = busy->serviceData.at(XRP_GATT_SERVICE_UUID);
      m_status.status = XRPUsageText(*busy, m_status);
      if (std::chrono::steady_clock::now() < m_handoffDeadline) {
        m_status.checkingAvailability = true;
        m_status.error = "Waiting for the other computer to disconnect.";
        // Keep the label visible while waiting for a fresh idle report.
        uv::Timer::SingleShot(m_loop, std::chrono::milliseconds{100},
                              [weak = weak_from_this(), id] {
                                if (auto self = weak.lock()) {
                                  self->CheckAvailabilityOnLoop(id);
                                }
                              });
        return;
      }
    }
    if (!m_status.startupBusyData.empty()) {
      // After a positive busy report, a timeout, scan error or cached
      // Device1 entry cannot authorize a connection.
      bool liveIdle =
          std::ranges::any_of(scan.devices, [&](const auto& device) {
            return matches(device) && device.advertisementReceived &&
                   !device.serviceData.contains(XRP_GATT_SERVICE_UUID);
          });
      if (!scan.error.empty() || busy != scan.devices.end() || !liveIdle) {
        m_status.connecting = false;
        m_status.error =
            "Disconnect the XRP from the other computer, then click Connect "
            "again.";
        wpi::util::println("HALSimXRP {}: {}. {}", m_targetAddress,
                           m_status.status, m_status.error);
        return;
      }
      m_status.startupBusyData.clear();
      m_status.error.clear();
    }
    // A missing report or a discovery error doesn't rule out a connection.
    address = m_targetAddress;
    type = m_targetAddressType;
    m_status.status = "Connecting";
  }
  ConnectOnLoop(std::move(address), type);
}

void HALSimXRP::ClearStartupBusyWarning() {
  std::scoped_lock lock(m_statusMutex);
  if (!m_status.startupBusyData.empty()) {
    m_status.startupBusyData.clear();
    m_status.status = "Disconnected";
    m_status.error.clear();
  }
}

void HALSimXRP::ConnectBluetooth(std::string address,
                                 XRPBluetoothAddressType type,
                                 std::string name) {
  RememberBluetoothTarget(std::move(address), type, std::move(name));
  // A device selected earlier may have acquired an owner since the scan.
  QueueAvailabilityCheck();
}

void HALSimXRP::ConnectDirect(std::string address, XRPBluetoothAddressType type,
                              std::string name) {
  RememberBluetoothTarget(address, type, std::move(name));
  m_exec->Send(
      [self = shared_from_this(), address = std::move(address),
       type]() mutable { self->ConnectOnLoop(std::move(address), type); });
}

void HALSimXRP::ConnectOnLoop(std::string address,
                              XRPBluetoothAddressType type) {
  CompletePendingCommand(false);
  m_xrp.ResetStatusPacketSequence();
  if (!m_bluetoothClient) {
    return;
  }
  m_bluetoothClient->Connect(MakeBluetoothConfig(std::move(address), type));
}

wpi::net::BluetoothLEPacketClientConfig HALSimXRP::MakeBluetoothConfig(
    std::string address, XRPBluetoothAddressType type) {
  wpi::net::BluetoothLEPacketClientConfig config;
  config.address = std::move(address);
  config.addressType = type;
  config.gattPsmCharacteristicUuid = XRP_GATT_PSM_CHARACTERISTIC_UUID;
  config.gattServiceUuid = XRP_GATT_SERVICE_UUID;
  config.gattControlCharacteristicUuid = XRP_GATT_CONTROL_CHARACTERISTIC_UUID;
  config.gattStatusCharacteristicUuid = XRP_GATT_STATUS_CHARACTERISTIC_UUID;
  config.maxPacketSize = MAX_BLUETOOTH_PACKET_SIZE;
  config.minReceivePacketSize = MAX_XRP_STATUS_PACKET_SIZE;
  return config;
}

void HALSimXRP::RememberBluetoothTarget(std::string address,
                                        XRPBluetoothAddressType type,
                                        std::string name) {
  std::string targetAddress;
  std::string targetName;
  std::string clientLabel;
  {
    std::scoped_lock lock(m_statusMutex);
    // Keep a confirmed busy report across a retry of the same selection.
    // Losing sight of that device does not establish that it was released.
    bool changed = type != m_targetAddressType || address != m_targetAddress;
    if (m_status.checkingAvailability ||
        (changed && !m_status.startupBusyData.empty())) {
      m_status.checkingAvailability = false;
      m_status.startupBusyData.clear();
      m_status.connecting = false;
      m_status.status = "Ready to connect";
    }
    m_status.error.clear();
    m_targetAddress = std::move(address);
    m_targetName = std::move(name);
    m_targetAddressType = type;
    m_status.targetAddress = m_targetAddress;
    m_status.targetName = m_targetName;
    m_status.addressType = m_targetAddressType;
    m_status.targetConfigured = !m_targetAddress.empty();
    targetAddress = m_targetAddress;
    targetName = m_targetName;
    clientLabel = m_status.clientLabel;
  }

  SaveBluetoothTarget(m_settingsPath, targetAddress, type, targetName,
                      clientLabel);
}

bool HALSimXRP::SetClientLabel(std::string_view label) {
  if (!IsValidClientLabel(label)) {
    return false;
  }
  SavedBluetoothTarget target;
  {
    std::scoped_lock lock(m_statusMutex);
    if (m_status.clientLabel == label) {
      return true;
    }
    m_status.clientLabel = label;
    target = {m_targetAddress, m_targetName, m_status.clientLabel,
              m_targetAddressType};
  }
  SaveBluetoothTarget(m_settingsPath, target.address, target.addressType,
                      target.name, target.clientLabel);
  if (m_exec && !m_loop.IsClosing()) {
    m_exec->Send([self = shared_from_this()] {
      self->m_labelPending = true;
      self->SendClientLabelOnLoop();
    });
  }
  return true;
}

void HALSimXRP::SendClientLabelOnLoop() {
  if (!m_labelPending || !m_connectedAt || m_pendingCommandResult) {
    return;
  }
  std::string label;
  {
    std::scoped_lock lock(m_statusMutex);
    label = m_status.clientLabel;
  }
  // Keep label changes separate from controls so older XRPs can ignore them.
  auto packet = m_xrp.MakeClientLabelPacket(label);
  auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds{100};
  if (m_bluetoothClient->SendQueuedUntil(packet, deadline)) {
    m_labelPending = false;
  }
}

void HALSimXRP::DisconnectBluetooth() {
  {
    std::scoped_lock lock(m_statusMutex);
    if (m_status.checkingAvailability) {
      m_status.checkingAvailability = false;
      m_status.connecting = false;
      m_status.status = "Disconnected by user";
      m_status.error.clear();
      m_status.startupBusyData.clear();
      return;
    }
  }
  m_exec->Send([self = shared_from_this()] {
    self->m_xrp.ResetStatusPacketSequence();
    if (self->m_bluetoothClient) {
      self->m_bluetoothClient->Disconnect("Disconnected by user");
    }
  });
}

std::future<bool> HALSimXRP::RenameBluetoothDevice(
    std::string_view deviceName) {
  return QueueDeviceCommand(CONTROL_DEVICE_NAME, deviceName);
}

std::future<bool> HALSimXRP::Identify() {
  return QueueDeviceCommand(CONTROL_IDENTIFY);
}

std::future<bool> HALSimXRP::QueueDeviceCommand(uint16_t fieldMask,
                                                std::string_view deviceName) {
  auto result = std::make_shared<std::promise<bool>>();
  auto future = result->get_future();
  if (!m_exec || m_loop.IsClosing() || !m_bluetoothClient) {
    result->set_value(false);
    return future;
  }
  auto deadline = std::chrono::steady_clock::now() + COMMAND_ACK_TIMEOUT;
  m_exec->Send([self = shared_from_this(), result, fieldMask, deadline,
                name = std::string{deviceName}] {
    self->SendDeviceCommandOnLoop(fieldMask, name, deadline, result);
  });
  return future;
}

void HALSimXRP::SendDeviceCommandOnLoop(
    uint16_t fieldMask, std::string_view deviceName,
    std::chrono::steady_clock::time_point deadline,
    std::shared_ptr<std::promise<bool>> result) {
  if (!m_bluetoothClient || !GetConnectionStatus().connected ||
      m_pendingCommandResult ||
      (fieldMask == CONTROL_DEVICE_NAME &&
       (deviceName.empty() ||
        deviceName.size() > CONTROL_DEVICE_NAME_MAX_LENGTH))) {
    result->set_value(false);
    return;
  }

  wpi::util::SmallVector<uv::Buffer, 4> sendBufs;
  wpi::net::raw_uv_ostream stream{sendBufs, [&] {
                                    std::lock_guard lock(m_buffer_mutex);
                                    return GetBufferPool().Allocate();
                                  }};
  uint16_t controlSeq = fieldMask == CONTROL_DEVICE_NAME
                            ? m_xrp.SetupRenameDeviceBuffer(stream, deviceName)
                            : m_xrp.SetupIdentifyBuffer(stream);

  size_t packetSize = 0;
  for (const auto& buf : sendBufs) {
    packetSize += buf.len;
  }

  std::vector<uint8_t> packet;
  if (packetSize <= MAX_BLUETOOTH_PACKET_SIZE) {
    packet.reserve(packetSize);
    for (const auto& buf : sendBufs) {
      const auto* data = reinterpret_cast<const uint8_t*>(buf.base);
      packet.insert(packet.end(), data, data + buf.len);
    }
  }

  {
    std::lock_guard lock(m_buffer_mutex);
    GetBufferPool().Release(sendBufs);
  }

  if (packet.empty() || !m_bluetoothClient->SendQueuedUntil(packet, deadline)) {
    result->set_value(false);
    return;
  }

  m_pendingCommandSeq = controlSeq;
  m_pendingCommandFieldMask = fieldMask;
  m_pendingCommandDeadline = deadline;
  m_pendingCommandResult = std::move(result);
  ArmCommandTimeout();
}

XRPConnectionStatus HALSimXRP::GetConnectionStatus() const {
  std::scoped_lock lock(m_statusMutex);
  return m_status;
}

XRPDataSnapshot HALSimXRP::GetDataSnapshot() const {
  return m_xrp.GetDataSnapshot();
}

void HALSimXRP::ParsePacket(std::span<const uint8_t> packet) {
  if (packet.size() < 3) {
    return;
  }

  // Hand this off to the XRP object to deal with the messages
  if (!m_xrp.HandleXRPUpdate(packet)) {
    return;
  }
  UpdateLatencyFromXRP(packet);
  CheckPendingCommandTimeout();
  UpdateCommandAckFromXRP(packet);
}

uv::SimpleBufferPool<4>& HALSimXRP::GetBufferPool() {
  static uv::SimpleBufferPool<4> bufferPool(MAX_BLUETOOTH_PACKET_SIZE);
  return bufferPool;
}

void HALSimXRP::SendStateToXRP(XRPControlData control) {
  CheckPendingCommandTimeout();
  if (m_connectedAt && control.packet.lastUpdate < *m_connectedAt) {
    return;
  }

  SendClientLabelOnLoop();

  // Only a real disabled DS sample can arm the gate. Queue exactly one
  // disabled write so a delayed platform dispatch cannot drop it and then
  // accept an enabled packet. Disconnect cancels the reservation.
  auto mode = m_startupGate.Prepare(control.enabled);
  wpi::util::SmallVector<uv::Buffer, 4> sendBufs;
  wpi::net::raw_uv_ostream stream{sendBufs, [&] {
                                    std::lock_guard lock(m_buffer_mutex);
                                    return GetBufferPool().Allocate();
                                  }};
  m_xrp.SetupXRPSendBuffer(stream, control);

  if (SendPacketToXRP(sendBufs, mode) &&
      mode == wpi::net::BluetoothPacketSendMode::QUEUED) {
    m_startupGate.submitted = true;
  }
}

bool HALSimXRP::SendPacketToXRP(std::span<uv::Buffer> sendBufs,
                                wpi::net::BluetoothPacketSendMode mode) {
  bool sent = false;
  if (m_bluetoothClient && m_connectedAt) {
    size_t packetSize = 0;
    for (const auto& buf : sendBufs) {
      packetSize += buf.len;
    }

    if (packetSize <= MAX_BLUETOOTH_PACKET_SIZE) {
      std::vector<uint8_t> packet;
      packet.reserve(packetSize);
      for (const auto& buf : sendBufs) {
        const auto* data = reinterpret_cast<const uint8_t*>(buf.base);
        packet.insert(packet.end(), data, data + buf.len);
      }

      if (m_bluetoothClient->Send(packet, mode)) {
        RecordControlPacketSent(packet);
        sent = true;
      }
    } else {
      SetError("XRP packet is larger than Bluetooth transport MTU");
    }
  }

  std::lock_guard lock(m_buffer_mutex);
  GetBufferPool().Release(sendBufs);
  return sent;
}

void HALSimXRP::RecordControlPacketSent(std::span<const uint8_t> packet) {
  if (packet.size() < 2) {
    return;
  }

  uint16_t seq = ReadUint16BE(packet.subspan(0, 2));
  m_controlPacketSendTimes[seq] = std::chrono::steady_clock::now();
  m_controlPacketSendOrder.push_back(seq);
  while (m_controlPacketSendOrder.size() > MAX_LATENCY_SEND_TIMES) {
    m_controlPacketSendTimes.erase(m_controlPacketSendOrder.front());
    m_controlPacketSendOrder.pop_front();
  }
}

void HALSimXRP::UpdateLatencyFromXRP(std::span<const uint8_t> packet) {
  auto timingEcho = ReadTimingEcho(packet);
  if (!timingEcho || timingEcho->controlRxAgeUs == INVALID_CONTROL_RX_AGE_US) {
    return;
  }

  if (m_haveLastLatencyControlSeq &&
      timingEcho->lastControlSeq == m_lastLatencyControlSeq) {
    return;
  }

  auto sendTime = m_controlPacketSendTimes.find(timingEcho->lastControlSeq);
  if (sendTime == m_controlPacketSendTimes.end()) {
    return;
  }

  auto now = std::chrono::steady_clock::now();
  auto roundTripLatencyMs =
      std::chrono::duration<double, std::milli>(now - sendTime->second).count();

  m_haveLastLatencyControlSeq = true;
  m_lastLatencyControlSeq = timingEcho->lastControlSeq;

  std::scoped_lock lock(m_statusMutex);
  m_status.RecordLatencySample(now, timingEcho->lastControlSeq,
                               roundTripLatencyMs,
                               timingEcho->controlRxAgeUs / 1000.0);
}

void HALSimXRP::UpdateCommandAckFromXRP(std::span<const uint8_t> packet) {
  auto commandAck = ReadCommandAck(packet);
  if (!commandAck || !m_pendingCommandResult ||
      commandAck->controlSeq != m_pendingCommandSeq ||
      commandAck->controlFieldMask != m_pendingCommandFieldMask) {
    return;
  }

  CompletePendingCommand(commandAck->result == COMMAND_ACK_SUCCESS);
}

void HALSimXRP::ArmCommandTimeout() {
  auto remaining = m_pendingCommandDeadline - std::chrono::steady_clock::now();
  if (remaining <= std::chrono::steady_clock::duration::zero()) {
    CompletePendingCommand(false);
    return;
  }
  // libuv bases timers on the start of the loop iteration. Recheck the
  // absolute deadline if the timer fires early, even when simulation is paused.
  uv::Timer::SingleShot(
      m_loop, std::chrono::ceil<std::chrono::milliseconds>(remaining),
      [weak = weak_from_this(), deadline = m_pendingCommandDeadline] {
        if (auto self = weak.lock();
            self && self->m_pendingCommandResult &&
            self->m_pendingCommandDeadline == deadline) {
          self->ArmCommandTimeout();
        }
      });
}

void HALSimXRP::CheckPendingCommandTimeout() {
  if (m_pendingCommandResult &&
      std::chrono::steady_clock::now() >= m_pendingCommandDeadline) {
    CompletePendingCommand(false);
  }
}

void HALSimXRP::CompletePendingCommand(bool success) {
  auto result = std::exchange(m_pendingCommandResult, nullptr);
  if (result) {
    result->set_value(success);
  }
}

void HALSimXRP::SetError(std::string_view error) {
  std::scoped_lock lock(m_statusMutex);
  m_status.error = error;
  m_status.status = error;
  m_status.connecting = false;
  m_status.connected = false;
}
