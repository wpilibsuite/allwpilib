// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "DBusRuntime.hpp"
#include "wpi/net/BluetoothLEPacketClient.hpp"

namespace wpi::net::linuxbluetooth {

struct BlueZDeviceInfo {
  std::string path;
  BluetoothLEDeviceInfo device;
  bool connected = false;
  bool bonded = false;
  std::string adapter;
};

const BlueZDeviceInfo* FindBluetoothDevice(
    const std::vector<BlueZDeviceInfo>& devices, std::string_view target,
    std::optional<BluetoothAddressType> type);

/**
 * Creates a pairing-agent reply scoped to one requested device.
 *
 * @param message incoming agent method call.
 * @param devicePath device being paired by this client.
 * @param reply generated method return or rejection, when handled.
 * @return whether the request was handled, unrecognized, or out of memory.
 */
DBusHandlerResult CreateBlueZPairingReply(DBusMessage* message,
                                          std::string_view devicePath,
                                          DBusMessagePtr* reply);

BluetoothLEDeviceScanResult ScanBlueZDevices(
    std::chrono::milliseconds timeout, std::string_view stopOnTarget = {},
    std::optional<BluetoothAddressType> type = {});
BluetoothLEPairingResult PairBlueZDevice(
    std::string_view target, bool markTrusted,
    const std::function<bool()>& canceled = {},
    const std::function<void()>& pairingStarted = {},
    std::optional<BluetoothAddressType> type = {},
    BluetoothLEDeviceInfo* identity = nullptr,
    std::string* adapterAddress = nullptr);

bool HasBlueZBond(std::string_view target, BluetoothAddressType type,
                  std::string_view adapterAddress);
std::string UnpairBlueZDevice(std::string_view target,
                              BluetoothAddressType type);
bool DisconnectBlueZDevice(std::string_view target, BluetoothAddressType type,
                           std::string* error);

}  // namespace wpi::net::linuxbluetooth
