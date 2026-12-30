// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <chrono>
#include <functional>
#include <span>

#include "wpi/net/uv/Udp.hpp"

namespace wpi::tsp {

using TimeSyncReceiveCallback = std::function<void(
    std::span<const uint8_t>, const sockaddr&, std::chrono::nanoseconds)>;

/**
 * Start receiving TSP datagrams on the UDP loop. The caller retains the UDP
 * handle for nonblocking sends and stops the loop before destroying it.
 *
 * @param udp Bound server socket or connected client socket.
 * @param callback Receives packet bytes, sender and local NT receive time.
 */
void StartTimeSyncReceive(wpi::net::uv::Udp& udp,
                          TimeSyncReceiveCallback callback);

}  // namespace wpi::tsp
