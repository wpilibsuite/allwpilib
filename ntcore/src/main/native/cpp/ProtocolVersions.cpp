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

std::span<const std::string_view> wpi::nt::GetClientProtocols(
    const ClientOptions& options) {
  static constexpr std::string_view PRIMARY_PROTOCOLS[] = {
      NT_TSP_PROTOCOL, PROTOCOL_4_2, PROTOCOL_4_1, PROTOCOL_4_0};
  static constexpr std::string_view TIME_SYNC_ONLY_PROTOCOLS[] = {
      NT_TSP_ONLY_PROTOCOL, NT_RTT_PROTOCOL};

  // Both lists put their UDP-capable protocol first. Never fall back from a
  // time-sync-only session to a connection that exchanges topics.
  std::span<const std::string_view> protocols = PRIMARY_PROTOCOLS;
  if (options.timeSyncOnly) {
    protocols = TIME_SYNC_ONLY_PROTOCOLS;
  }
  switch (options.timeSyncMode) {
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
  static constexpr std::string_view PROTOCOLS[] = {
      NT_TSP_PROTOCOL, NT_TSP_ONLY_PROTOCOL, PROTOCOL_4_2,
      PROTOCOL_4_1,    PROTOCOL_4_0,         NT_RTT_PROTOCOL};
  // Only the first two protocols require a running UDP responder.
  return std::span{PROTOCOLS}.subspan(useUdp ? 0 : 2);
}

unsigned int wpi::nt::ProtocolStringToVersion(std::string_view proto) {
  if (proto == PROTOCOL_4_2 || proto == NT_TSP_PROTOCOL ||
      proto == NT_TSP_ONLY_PROTOCOL) {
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
