// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <span>
#include <string_view>
#include <vector>

#include "wpi/halsim/xrp/XRPConnectionStatus.hpp"
#include "wpi/net/BluetoothLEPacketClient.hpp"

namespace wpilibxrp {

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
  return devices.empty() ? -1
                         : std::clamp(previousIndex, 0,
                                      static_cast<int>(devices.size()) - 1);
}

}  // namespace wpilibxrp
