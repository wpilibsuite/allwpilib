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
