// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <span>
#include <string_view>

#include "wpi/nt/ntcore_cpp.hpp"

namespace wpi::nt {

static constexpr unsigned int NT_4_0 = 0x0400;
static constexpr unsigned int NT_4_1 = 0x0401;
static constexpr unsigned int NT_4_2 = 0x0402;

inline constexpr std::string_view NT_TSP_PROTOCOL =
    "v4.2.tsp2.networktables.first.wpi.edu";
inline constexpr std::string_view NT_TSP_ONLY_PROTOCOL =
    "tsp2.networktables.first.wpi.edu";
inline constexpr std::string_view NT_RTT_PROTOCOL =
    "rtt.networktables.first.wpi.edu";

/**
 * Checks whether the connection carries clock measurements without topics.
 *
 * @param protocol Negotiated WebSocket subprotocol.
 * @return True for a time-sync-only connection.
 */
constexpr bool IsTimeSyncOnlyProtocol(std::string_view protocol) {
  return protocol == NT_TSP_ONLY_PROTOCOL || protocol == NT_RTT_PROTOCOL;
}

/**
 * Gets the client WebSocket subprotocols in order of preference.
 *
 * @param options Client startup options.
 * @return Supported subprotocol names.
 */
std::span<const std::string_view> GetClientProtocols(
    const ClientOptions& options);

/**
 * Gets the server WebSocket subprotocols in order of preference.
 *
 * @param useUdp Whether the UDP time server is listening.
 * @return Supported subprotocol names, including time-sync-only subprotocols.
 */
std::span<const std::string_view> GetServerProtocols(bool useUdp);

/**
 * Gets the protocol revision for a negotiated WebSocket subprotocol.
 *
 * @param proto Negotiated subprotocol name.
 * @return Protocol revision, or zero for an unknown subprotocol.
 */
unsigned int ProtocolStringToVersion(std::string_view proto);

}  // namespace wpi::nt
