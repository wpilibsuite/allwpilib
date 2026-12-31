// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/SystemcoreResolverClient.hpp"

#include <stdint.h>

#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "MulticastServiceName.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/StringExtras.hpp"

using namespace wpi::net;

static constexpr std::string_view SYSTEMCORE_SERVICE_TYPE = "_Systemcore._tcp";

static std::string Ipv4AddressToString(uint32_t address) {
  return std::format("{}.{}.{}.{}", (address >> 24) & 0xff,
                     (address >> 16) & 0xff, (address >> 8) & 0xff,
                     address & 0xff);
}

static bool HasMatchingTeam(const MulticastResolverClient::ServiceData& data,
                            std::string_view team) {
  for (auto&& [key, value] : data.txt) {
    if (key == "team") {
      return wpi::util::trim(value) == team;
    }
  }
  return false;
}

std::shared_ptr<SystemcoreResolverClient> SystemcoreResolverClient::Create(
    wpi::net::uv::Loop& loop, wpi::util::Logger& logger, unsigned int port) {
  auto client = std::make_shared<SystemcoreResolverClient>(
      loop, logger, std::nullopt, port, private_init{});
  if (!client->Init()) {
    return nullptr;
  }
  return client;
}

std::shared_ptr<SystemcoreResolverClient> SystemcoreResolverClient::Create(
    wpi::net::uv::Loop& loop, wpi::util::Logger& logger, std::string_view team,
    unsigned int port) {
  auto client = std::make_shared<SystemcoreResolverClient>(
      loop, logger, std::string{wpi::util::trim(team)}, port, private_init{});
  if (!client->Init()) {
    return nullptr;
  }
  return client;
}

std::shared_ptr<SystemcoreResolverClient>
SystemcoreResolverClient::CreateForDiscovery(wpi::net::uv::Loop& loop,
                                             wpi::util::Logger& logger) {
  auto client = std::make_shared<SystemcoreResolverClient>(
      loop, logger, std::nullopt, std::nullopt, private_init{});
  if (!client->Init()) {
    return nullptr;
  }
  return client;
}

SystemcoreResolverClient::SystemcoreResolverClient(
    wpi::net::uv::Loop& loop, wpi::util::Logger& logger,
    std::optional<std::string> team, std::optional<unsigned int> port,
    const private_init&)
    : m_loop{loop}, m_logger{logger}, m_team{std::move(team)}, m_port{port} {}

SystemcoreResolverClient::~SystemcoreResolverClient() = default;

bool SystemcoreResolverClient::Init() {
  m_resolver =
      MulticastResolverClient::Create(m_loop, m_logger, SYSTEMCORE_SERVICE_TYPE,
                                      /*autoRestart=*/m_port.has_value());
  if (!m_resolver) {
    return false;
  }

  auto selfWeak = weak_from_this();
  m_resolver->serviceResolved.connect([selfWeak](ServiceData data) {
    if (auto self = selfWeak.lock()) {
      self->HandleResolved(std::move(data));
    }
  });
  return true;
}

void SystemcoreResolverClient::Close() {
  if (m_resolver) {
    m_resolver->Close();
    m_resolver.reset();
  }
}

void SystemcoreResolverClient::HandleResolved(ServiceData data) {
  if (!detail::IsSystemcoreServiceName(data.serviceName)) {
    return;
  }

  serviceResolved(data);
  // A serviceResolved callback can close the client.
  if (!m_resolver || !m_port || (m_team && !HasMatchingTeam(data, *m_team))) {
    return;
  }

  serverResolved(ServerData{std::move(data.serviceName),
                            Ipv4AddressToString(data.ipv4Address), *m_port});
}
