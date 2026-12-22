// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <algorithm>
#include <string_view>

#include "wpi/util/StringExtras.hpp"

namespace wpi::net::detail {

// DNS caches can retain the original casing of any label. Only ASCII letters
// are case insensitive in DNS names (RFC 4343).
constexpr bool DnsNamesEqual(std::wstring_view lhs, std::wstring_view rhs) {
  auto fold = [](wchar_t c) {
    return c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c;
  };
  return std::ranges::equal(lhs, rhs, {}, fold, fold);
}

constexpr std::wstring_view GetServiceInstanceName(
    std::wstring_view fullName, std::wstring_view serviceType) {
  if (fullName.size() > serviceType.size()) {
    auto pos = fullName.size() - serviceType.size();
    if (fullName[pos - 1] == L'.' &&
        DnsNamesEqual(fullName.substr(pos), serviceType)) {
      return fullName.substr(0, pos - 1);
    }
  }
  return fullName;
}

inline bool IsSystemcoreServiceName(std::string_view name) {
  return wpi::util::starts_with_lower(name, "Systemcore-FIRST");
}

}  // namespace wpi::net::detail
