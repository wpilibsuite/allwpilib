// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "MulticastServiceName.hpp"

#include <string_view>

#include <catch2/catch_test_macros.hpp>

using namespace wpi::net;

TEST_CASE("DNS records match across differences in ASCII case",
          "[multicast][service-discovery]") {
  CHECK(detail::DnsNamesEqual(L"_SystemCore._tcp.local",
                              L"_Systemcore._tcp.local"));
  CHECK(detail::DnsNamesEqual(L"SystemCore-FIRST._systemcore._tcp.local",
                              L"Systemcore-FIRST._Systemcore._TCP.LOCAL"));
  CHECK(detail::DnsNamesEqual(L"Robot.local", L"ROBOT.LOCAL"));
  CHECK_FALSE(detail::DnsNamesEqual(L"Robot.local", L"Robot2.local"));
  CHECK_FALSE(detail::DnsNamesEqual(L"Robot.local", L"Other.local"));
  CHECK_FALSE(detail::DnsNamesEqual(L"\u00c4.local", L"\u00e4.local"));
}

TEST_CASE("Service instance keeps its spelling and loses only the type suffix",
          "[multicast][service-discovery]") {
  constexpr std::wstring_view type = L"_Systemcore._tcp.local";
  CHECK(detail::GetServiceInstanceName(
            L"SystemCore-FIRST (2)._SystemCore._TCP.local", type) ==
        L"SystemCore-FIRST (2)");
  constexpr std::wstring_view embedded = L"Name._Systemcore._tcp.local.more";
  CHECK(detail::GetServiceInstanceName(embedded, type) == embedded);
  CHECK(detail::GetServiceInstanceName(L"Name", type) == L"Name");
}

TEST_CASE("Systemcore discovery requires the prefix regardless of case",
          "[multicast][service-discovery]") {
  CHECK(detail::IsSystemcoreServiceName("SystemCore-FIRST"));
  CHECK(detail::IsSystemcoreServiceName("Systemcore-FIRST"));
  CHECK(detail::IsSystemcoreServiceName("SYSTEMCORE-first (2)"));
  CHECK_FALSE(detail::IsSystemcoreServiceName("Systemcore-OTHER"));
  CHECK_FALSE(detail::IsSystemcoreServiceName("Other-Systemcore-FIRST"));
}
