// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "ProtocolVersions.hpp"

#include "wpi/nt/ntcore_cpp.hpp"

using namespace wpi::nt;

static constexpr std::string_view PROTOCOL_4_2 =
    "v4.2.networktables.first.wpi.edu";
static constexpr std::string_view PROTOCOL_4_1 =
    "v4.1.networktables.first.wpi.edu";
static constexpr std::string_view PROTOCOL_4_0 = "networktables.first.wpi.edu";

static constexpr std::string_view PROTOCOLS[] = {
    NT_TSP_PROTOCOL, PROTOCOL_4_2, PROTOCOL_4_1, PROTOCOL_4_0, NT_RTT_PROTOCOL};

std::span<const std::string_view> wpi::nt::GetClientProtocols(
    TimeSyncMode mode) {
  // Exclude the server's RTT-only subprotocol.
  auto protocols = std::span{PROTOCOLS}.first(std::size(PROTOCOLS) - 1);
  switch (mode) {
    case TimeSyncMode::AUTO:
      return protocols;
    case TimeSyncMode::REQUIRE_UDP:
      return protocols.first(1);
    case TimeSyncMode::WEBSOCKET:
      return protocols.subspan(1);
  }
  return {};
}

std::span<const std::string_view> wpi::nt::GetServerProtocols(bool useUdp) {
  std::span<const std::string_view> protocols{PROTOCOLS};
  return useUdp ? protocols : protocols.subspan(1);
}

unsigned int wpi::nt::ProtocolStringToVersion(std::string_view proto) {
  if (proto == PROTOCOL_4_2 || proto == NT_TSP_PROTOCOL) {
    return NT_4_2;
  }
  if (proto == PROTOCOL_4_1 || proto == NT_RTT_PROTOCOL) {
    return NT_4_1;
  }
  if (proto == PROTOCOL_4_0) {
    return NT_4_0;
  }
  return 0;
}
