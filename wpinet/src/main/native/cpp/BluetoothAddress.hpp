// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>

#include "wpi/net/BluetoothLEPacketClient.hpp"
#include "wpi/util/StringExtras.hpp"

namespace wpi::net::detail {

inline constexpr size_t BLUETOOTH_ADDRESS_LENGTH = 17;  // AA:BB:CC:DD:EE:FF

// In display order the first octet is the most significant byte of the address.
inline std::optional<uint64_t> ParseBluetoothAddress(std::string_view text) {
  if (text.size() != BLUETOOTH_ADDRESS_LENGTH) {
    return std::nullopt;
  }

  uint64_t address = 0;
  for (auto octet : text | std::views::split(':')) {
    if (octet.size() != 2) {
      return std::nullopt;
    }
    auto byte = wpi::util::parse_integer<uint8_t>(std::string_view{octet}, 16);
    if (!byte) {
      return std::nullopt;
    }
    address = (address << 8) | *byte;
  }
  return address;
}

inline std::string FormatBluetoothAddress(uint64_t address) {
  return std::format("{:02X}:{:02X}:{:02X}:{:02X}:{:02X}:{:02X}",
                     (address >> 40) & 0xff, (address >> 32) & 0xff,
                     (address >> 24) & 0xff, (address >> 16) & 0xff,
                     (address >> 8) & 0xff, address & 0xff);
}

// Bluetooth transmits the least significant UUID octet first.
inline std::string FormatBluetoothServiceUuid(
    std::span<const uint8_t, 16> bytes) {
  std::string result;
  result.reserve(36);
  for (int i = 15; i >= 0; --i) {
    if (i == 11 || i == 9 || i == 7 || i == 5) {
      result += '-';
    }
    result += std::format("{:02x}", bytes[i]);
  }
  return result;
}

// AD types 0x16, 0x20 and 0x21 carry a little-endian UUID prefix.
inline std::string ServiceDataUuid(std::span<const uint8_t> bytes) {
  if (bytes.size() == 16) {
    return FormatBluetoothServiceUuid(bytes.first<16>());
  }
  if (bytes.size() != 2 && bytes.size() != 4) {
    return {};
  }
  uint32_t value = 0;
  for (auto byte : bytes | std::views::reverse) {
    value = (value << 8) | byte;
  }
  return std::format("{:08x}-0000-1000-8000-00805f9b34fb", value);
}

// Each primary advertisement starts a new snapshot. A scan response can
// append data or replace a value for the same UUID.
inline void MergeServiceData(BluetoothLEDeviceInfo& device, uint8_t type,
                             std::span<const uint8_t> bytes) {
  size_t width;
  switch (type) {
    case 0x16:
      width = 2;
      break;
    case 0x20:
      width = 4;
      break;
    case 0x21:
      width = 16;
      break;
    default:
      return;
  }
  if (bytes.size() < width) {
    return;
  }
  auto uuid = ServiceDataUuid(bytes.first(width));
  auto payload = bytes.subspan(width);
  device.serviceData[uuid].assign(payload.begin(), payload.end());
}

inline size_t GattValueCapacity(size_t mtu) {
  return mtu > 3 ? std::min<size_t>(512, mtu - 3) : 0;
}

// Windows device IDs can embed an address in either form. Prefer the first
// colon-separated address, even if a compact address appears earlier.
inline std::string ExtractBluetoothAddress(std::string_view text) {
  for (size_t i = 0; i + BLUETOOTH_ADDRESS_LENGTH <= text.size(); ++i) {
    if (auto address =
            ParseBluetoothAddress(text.substr(i, BLUETOOTH_ADDRESS_LENGTH))) {
      return FormatBluetoothAddress(*address);
    }
  }

  // A compact address occupies a whole run of 12 hex digits. Longer runs can
  // occur elsewhere in a device ID and must be skipped as a unit.
  auto first = text.begin();
  while (first != text.end()) {
    first = std::find_if(first, text.end(), wpi::util::isHexDigit);
    auto last = std::find_if_not(first, text.end(), wpi::util::isHexDigit);
    std::string_view digits{first, last};
    if (digits.size() == 12) {
      return FormatBluetoothAddress(
          *wpi::util::parse_integer<uint64_t>(digits, 16));
    }
    first = last;
  }
  return {};
}

}  // namespace wpi::net::detail
