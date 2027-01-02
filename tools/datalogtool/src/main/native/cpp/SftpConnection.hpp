// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <unordered_map>

#include "Sftp.hpp"
#include "wpi/net/MulticastResolverClient.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Tcp.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/function_ref.hpp"

namespace sftp::detail {

namespace uv = wpi::net::uv;

/**
 * Selects the SSH endpoint for a matching service announcement.
 *
 * @param target Requested team or local hostname.
 * @param data Systemcore or SSH service discovered by wpinet.
 * @param port SSH port to use regardless of the advertised service port.
 * @return The socket address, or nullopt for an unusable or unrelated record.
 */
inline std::optional<sockaddr_in> GetServiceAddress(
    const ServerTarget& target,
    const wpi::net::MulticastResolverClient::ServiceData& data, int port) {
  if (!data.ipv4Address) {
    return std::nullopt;
  }
  if (!target.team.empty()) {
    // CreateForDiscovery emits all FIRST Systemcores before team filtering.
    auto team = std::ranges::find_if(
        data.txt, [](const auto& entry) { return entry.first == "team"; });
    if (team == data.txt.end() ||
        wpi::util::trim(team->second) != target.team) {
      return std::nullopt;
    }
  } else if (!target.MatchesHost(data.hostName)) {
    return std::nullopt;
  }
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(port));
  addr.sin_addr.s_addr = htonl(data.ipv4Address);
  return addr;
}

/** Races discovered addresses against the system lookup on a private loop. */
class ConnectionAttempts {
 public:
  /** Creates the private event loop and the timer for direct connections. */
  ConnectionAttempts() {
    if (!loop) {
      throw Exception{"Cannot initialize the SSH connection"};
    }
    m_tcpTimer = uv::Timer::Create(loop);
    if (!m_tcpTimer) {
      throw Exception{"Cannot initialize the connection timer"};
    }
    // Don't keep the loop alive once all attempts have failed.
    m_tcpTimer->Unreference();
    m_tcpTimer->timeout.connect([this] { loop->Stop(); });
    loop->error.connect([this](uv::Error err) { m_lookupError = err; });
  }

  /** Closes the connected socket and drains any outstanding system lookup. */
  ~ConnectionAttempts() {
    loop->SetClosing();
    loop->Walk([](uv::Handle& handle) { handle.Close(); });
    loop->Run();
  }

  ConnectionAttempts(const ConnectionAttempts&) = delete;
  ConnectionAttempts& operator=(const ConnectionAttempts&) = delete;

  /**
   * Tries an address, skipping duplicate IPv4 addresses.
   *
   * @param address Address with the SSH port.
   */
  void StartAttempt(const sockaddr& address) {
    bool ipv4 = address.sa_family == AF_INET;
    auto ip =
        ipv4 ? reinterpret_cast<const sockaddr_in&>(address).sin_addr.s_addr
             : 0;
    if (ipv4 && m_attempted.contains(ip)) {
      return;
    }
    if (auto tcp = uv::Tcp::Create(loop)) {
      if (ipv4) {
        m_attempted.emplace(ip, tcp);
      }
      tcp->error.connect([this, handle = tcp.get()](uv::Error err) {
        if (err.code() != UV_ECANCELED) {
          m_tcpError = err;
          handle->Close();
        }
      });
      tcp->Connect(address, [this, tcp] {
        if (!m_stream && !tcp->IsClosing()) {
          m_stream = tcp;
          loop->Stop();
        }
      });
    }
  }

  /**
   * Starts the direct TCP attempts with their own timeout.
   *
   * @param addresses Addresses returned by the system lookup.
   * @param timeout Time allowed for TCP after the system lookup completes.
   */
  void Resolved(const addrinfo& addresses, std::chrono::milliseconds timeout) {
    if (loop->IsClosing()) {
      return;
    }
    m_tcpTimer->Start(timeout);
    for (auto addr = &addresses; addr; addr = addr->ai_next) {
      StartAttempt(*addr->ai_addr);
    }
  }

  /**
   * Runs the loop until a connection succeeds or all sources are exhausted.
   *
   * @param discoveryTimeout Time allowed for mDNS.
   * @param stopDiscovery Stops the resolvers, or empty if not browsing.
   * @return First connected stream, or null if all attempts failed.
   */
  std::shared_ptr<uv::Tcp> Run(std::chrono::milliseconds discoveryTimeout,
                               wpi::util::function_ref<void()> stopDiscovery) {
    if (stopDiscovery) {
      uv::Timer::SingleShot(loop, discoveryTimeout, [&] {
        stopDiscovery();
        stopDiscovery = nullptr;
        // Before DNS returns, only discovered IPv4 attempts can be pending.
        // Let the lookup retry canceled addresses, but not failed ones.
        if (!m_tcpTimer->IsActive()) {
          std::erase_if(m_attempted, [this](const auto& entry) {
            auto& tcp = entry.second;
            if (tcp->IsClosing() || tcp == m_stream) {
              return false;
            }
            // Prefer the TCP timeout over a DNS error, even if DNS fails later.
            if (!m_tcpError) {
              m_tcpError = uv::Error{UV_ETIMEDOUT};
            }
            tcp->Close();
            return true;
          });
        }
      });
    }
    loop->Run();

    loop->SetClosing();
    if (stopDiscovery) {
      stopDiscovery();
    }
    loop->Walk([this](uv::Handle& handle) {
      if (&handle != m_stream.get()) {
        handle.Close();
      }
    });
    // If mDNS won, let SSH start without waiting for the OS lookup.
    loop->Run(uv::Loop::Mode::NO_WAIT);
    m_attempted.clear();
    return m_stream;
  }

  /** Returns the TCP failure, falling back to a lookup error or timeout. */
  uv::Error GetError() const { return m_tcpError ? m_tcpError : m_lookupError; }

  const std::shared_ptr<uv::Loop> loop = uv::Loop::Create();

 private:
  std::shared_ptr<uv::Timer> m_tcpTimer;
  std::shared_ptr<uv::Tcp> m_stream;
  std::unordered_map<uint32_t, std::shared_ptr<uv::Tcp>> m_attempted;
  uv::Error m_tcpError;
  uv::Error m_lookupError{UV_ETIMEDOUT};
};

}  // namespace sftp::detail
