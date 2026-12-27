// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "wpi/halsim/xrp/XRP.hpp"
#include "wpi/halsim/xrp/XRPConnectionStatus.hpp"
#include "wpi/net/BluetoothLEPacketClient.hpp"

namespace wpilibxrp {

/**
 * Reads the version 1 in-use advertisement for a scanned device.
 *
 * @param device Scanned Bluetooth device.
 * @return The label, empty for an anonymous session, or nullopt without a
 *         valid in-use advertisement. The view refers to the device data.
 */
inline std::optional<std::string_view> GetXRPBusyLabel(
    const wpi::net::BluetoothLEDeviceInfo& device) {
  auto it = device.serviceData.find(XRP_GATT_SERVICE_UUID);
  if (it == device.serviceData.end()) {
    return std::nullopt;
  }
  const auto& data = it->second;
  // Version, four board ID bytes, and zero to eight printable label bytes.
  if (data.size() < 5 || data[0] != 1) {
    return std::nullopt;
  }
  std::string_view label{reinterpret_cast<const char*>(data.data() + 5),
                         data.size() - 5};
  if (!IsValidClientLabel(label)) {
    return std::nullopt;
  }
  return label;
}

/**
 * Identifies XRP scan results and restores the default name for passive scans.
 *
 * @param device Scan result, possibly without a scan response.
 * @return True if the device has an XRP name or valid in-use advertisement.
 */
inline bool PrepareXRPDevice(wpi::net::BluetoothLEDeviceInfo& device) {
  if (device.name.starts_with("WPIXRP-")) {
    return true;
  }
  if (!GetXRPBusyLabel(device)) {
    return false;
  }
  const auto& data = device.serviceData.at(XRP_GATT_SERVICE_UUID);
  device.name = std::format("WPIXRP-{:02x}{:02x}-{:02x}{:02x}", data[1],
                            data[2], data[3], data[4]);
  return true;
}

/**
 * Describes a scan result, giving the local connection precedence.
 *
 * @param device Scanned device.
 * @param status Current simulator connection.
 * @return The usage description or an empty string for an idle device.
 */
inline std::string XRPUsageText(const wpi::net::BluetoothLEDeviceInfo& device,
                                const XRPConnectionStatus& status) {
  if (status.connected && device.target == status.targetAddress &&
      device.addressType == status.addressType) {
    return "Connected here";
  }
  auto label = GetXRPBusyLabel(device);
  if (!label) {
    return {};
  }
  return label->empty() ? "In use" : std::format("In use by {}", *label);
}

inline bool ShouldDisconnectOnXRPSelection(
    const XRPConnectionStatus& status,
    const wpi::net::BluetoothLEDeviceInfo& device) {
  return (status.connected || status.connecting) &&
         (device.target != status.targetAddress ||
          device.addressType != status.addressType);
}

inline int FindXRPDevice(
    std::span<const wpi::net::BluetoothLEDeviceInfo> devices,
    std::string_view target, wpi::net::BluetoothAddressType addressType) {
  auto device = std::ranges::find_if(devices, [=](const auto& candidate) {
    return candidate.target == target && candidate.addressType == addressType;
  });
  return device == devices.end() ? -1
                                 : static_cast<int>(device - devices.begin());
}

inline int GetXRPScanSelection(
    std::vector<wpi::net::BluetoothLEDeviceInfo>& devices,
    const XRPConnectionStatus& status, std::string_view target,
    wpi::net::BluetoothAddressType addressType, int previousIndex) {
  // A connected XRP may stop advertising and disappear from discovery.
  if ((status.connected || status.connecting) &&
      !status.targetAddress.empty()) {
    int index =
        FindXRPDevice(devices, status.targetAddress, status.addressType);
    if (index >= 0) {
      // Do not leave our own broadcast marked busy after disconnecting.
      if (status.connected) {
        devices[index].serviceData.erase(XRP_GATT_SERVICE_UUID);
      }
      return index;
    }
    devices.push_back(
        {status.targetAddress, status.targetName, status.addressType});
    return static_cast<int>(devices.size()) - 1;
  }

  int index = FindXRPDevice(devices, target, addressType);
  if (index >= 0) {
    return index;
  }
  if (devices.empty()) {
    return -1;
  }
  index = std::clamp(previousIndex, 0, static_cast<int>(devices.size()) - 1);
  if (GetXRPBusyLabel(devices[index])) {
    auto available = std::ranges::find_if(
        devices, [](const auto& device) { return !GetXRPBusyLabel(device); });
    if (available != devices.end()) {
      return static_cast<int>(available - devices.begin());
    }
  }
  return index;
}

}  // namespace wpilibxrp
