// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <span>
#include <string_view>

namespace wpi::nt {

static constexpr unsigned int NT_4_0 = 0x0400;
static constexpr unsigned int NT_4_1 = 0x0401;
static constexpr unsigned int NT_4_2 = 0x0402;

inline constexpr std::string_view NT_TSP_PROTOCOL =
    "v4.2.tsp2.networktables.first.wpi.edu";
inline constexpr std::string_view NT_RTT_PROTOCOL =
    "rtt.networktables.first.wpi.edu";

/**
 * Gets the WebSocket subprotocols in order of preference.
 *
 * @param server Include the server's RTT-only subprotocol.
 * @param useUdp Offer the TSP v2 variant in addition to baseline NT 4.2.
 * @return Supported subprotocol names.
 */
std::span<const std::string_view> GetProtocols(bool server, bool useUdp);

/**
 * Gets the protocol revision for a negotiated WebSocket subprotocol.
 *
 * @param proto Negotiated subprotocol name.
 * @return Protocol revision, or zero for an unknown subprotocol.
 */
unsigned int ProtocolStringToVersion(std::string_view proto);

}  // namespace wpi::nt
