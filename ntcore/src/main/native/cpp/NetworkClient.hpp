// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "INetworkClient.hpp"
#include "net/ClientImpl.hpp"
#include "net/ClientMessageQueue.hpp"
#include "net/Message.hpp"
#include "net/TimeSyncClient.hpp"
#include "net/WebSocketConnection.hpp"
#include "wpi/net/DsClient.hpp"
#include "wpi/net/EventLoopRunner.hpp"
#include "wpi/net/MulticastResolverClient.hpp"
#include "wpi/net/ParallelTcpConnector.hpp"
#include "wpi/net/SystemcoreResolverClient.hpp"
#include "wpi/net/WebSocket.hpp"
#include "wpi/net/uv/Async.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/nt/ntcore_cpp.hpp"

namespace wpi::util {
class Logger;
}  // namespace wpi::util

namespace wpi::nt::net {
class ILocalStorage;
}  // namespace wpi::nt::net

namespace wpi::nt {

class IConnectionList;

class NetworkClientBase : public INetworkClient {
 public:
  NetworkClientBase(int inst, std::string_view id,
                    net::ILocalStorage& localStorage, IConnectionList& connList,
                    wpi::util::Logger& logger);
  ~NetworkClientBase() override;

  void Disconnect() override;

  void StartDSClient(unsigned int port) override;
  void StopDSClient() override;

  void FlushLocal() override;
  void Flush() override;

 protected:
  void DoSetServers(
      std::span<const std::pair<std::string, unsigned int>> servers,
      std::optional<ServerResolver> resolver, unsigned int defaultPort);
  void DoSetServers(
      std::span<const std::pair<std::string, unsigned int>> servers,
      unsigned int defaultPort);

  virtual void TcpConnected(wpi::net::uv::Tcp& tcp) = 0;
  virtual void ForceDisconnect(std::string_view reason) = 0;
  virtual void DoDisconnect(std::string_view reason);
  void ProcessResolverData(const ServerResolver& resolver,
                           wpi::net::MulticastResolverClient::ServiceData data);
  void ProcessSystemcoreData(
      wpi::net::SystemcoreResolverClient::ServerData data);
  bool AddResolvedServer(std::pair<std::string, unsigned int> server);
  void StartResolvers();
  void StopResolvers();
  void UpdateConnectorServers();

  // invariants
  int m_inst;
  net::ILocalStorage& m_localStorage;
  IConnectionList& m_connList;
  wpi::util::Logger& m_logger;
  std::string m_id;

  // used only from loop
  std::shared_ptr<wpi::net::ParallelTcpConnector> m_parallelConnect;
  std::shared_ptr<wpi::net::uv::Timer> m_readLocalTimer;
  std::shared_ptr<wpi::net::uv::Timer> m_sendOutgoingTimer;
  std::shared_ptr<wpi::net::uv::Async<>> m_flushLocal;
  std::shared_ptr<wpi::net::uv::Async<>> m_flush;

  using Queue = net::LocalClientMessageQueue;
  net::ClientMessage m_localMsgs[Queue::BLOCK_SIZE];

  std::vector<std::pair<std::string, unsigned int>> m_servers;
  std::optional<ServerResolver> m_serverResolver;
  std::vector<std::pair<std::string, unsigned int>> m_resolvedServers;
  std::shared_ptr<wpi::net::MulticastResolverClient> m_mdnsResolver;
  std::shared_ptr<wpi::net::SystemcoreResolverClient> m_systemCoreResolver;

  std::pair<std::string, unsigned int> m_dsClientServer{"", 0};
  std::shared_ptr<wpi::net::DsClient> m_dsClient;

  // shared with user
  std::atomic<wpi::net::uv::Async<>*> m_flushLocalAtomic{nullptr};
  std::atomic<wpi::net::uv::Async<>*> m_flushAtomic{nullptr};

  Queue m_localQueue;

  int m_connHandle = 0;

  wpi::net::EventLoopRunner m_loopRunner;
  wpi::net::uv::Loop& m_loop;
};

class NetworkClient final : public NetworkClientBase {
 public:
  NetworkClient(
      int inst, std::string_view id, net::ILocalStorage& localStorage,
      IConnectionList& connList, wpi::util::Logger& logger,
      const ClientOptions& options,
      std::function<void(const wpi::tsp::ClockModel&)> timeSyncUpdated);
  ~NetworkClient() final;

  void SetServers(
      std::span<const std::pair<std::string, unsigned int>> servers) final {
    DoSetServers(servers, std::nullopt, NT_DEFAULT_PORT);
  }

  void SetServers(std::span<const std::pair<std::string, unsigned int>> servers,
                  const ServerResolver& resolver) final {
    DoSetServers(servers, resolver, NT_DEFAULT_PORT);
  }

 private:
  void HandleLocal();
  void StartTimeSync(const ConnectionInfo& connInfo);
  void StopTimeSync();
  void TcpConnected(wpi::net::uv::Tcp& tcp) final;
  void WsConnected(wpi::net::WebSocket& ws, wpi::net::uv::Tcp& tcp,
                   std::string_view protocol);
  void ForceDisconnect(std::string_view reason) override;
  void DoDisconnect(std::string_view reason) override;

  const ClientOptions m_options;
  std::function<void(const wpi::tsp::ClockModel&)> m_timeSyncUpdated;
  std::shared_ptr<net::WebSocketConnection> m_wire;
  std::unique_ptr<net::ClientImpl> m_clientImpl;
  std::unique_ptr<wpi::tsp::TimeSyncClient> m_tspClient;
  std::shared_ptr<wpi::net::uv::Async<wpi::tsp::ClockModel>> m_timeSyncAsync;
  std::pair<std::string, unsigned int> m_retryWithoutUdp;
};

}  // namespace wpi::nt
