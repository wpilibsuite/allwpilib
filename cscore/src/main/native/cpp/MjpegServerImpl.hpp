// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <semaphore>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "SinkImpl.hpp"
#include "wpi/net/NetworkAcceptor.hpp"
#include "wpi/util/SafeThread.hpp"

namespace wpi::cs {

class SourceImpl;

class MjpegServerImpl : public SinkImpl {
 public:
  MjpegServerImpl(std::string_view name, wpi::util::Logger& logger,
                  Notifier& notifier, Telemetry& telemetry,
                  std::string_view listenAddress, int port,
                  std::unique_ptr<wpi::net::NetworkAcceptor> acceptor,
                  std::chrono::milliseconds timeout = std::chrono::seconds{5});
  ~MjpegServerImpl() override;

  void Stop();
  std::string GetListenAddress() { return m_listenAddress; }
  int GetPort() { return m_port; }

 private:
  void SetSourceImpl(std::shared_ptr<SourceImpl> source) override;

  void ServerThreadMain();

  class ConnThread;

  // Never changed, so not protected by mutex
  std::string m_listenAddress;
  int m_port;

  std::unique_ptr<wpi::net::NetworkAcceptor> m_acceptor;
  std::atomic_bool m_active;  // set to false to terminate threads
  std::thread m_serverThread;

  // Leave room for settings requests while all stream slots are occupied.
  static constexpr int MAX_STREAMS = 10;
  static constexpr size_t MAX_CONNECTIONS = MAX_STREAMS + 2;
  const std::chrono::milliseconds m_timeout;
  std::counting_semaphore<MAX_STREAMS> m_streamSlots{MAX_STREAMS};
  std::vector<wpi::util::SafeThreadOwner<ConnThread>> m_connThreads;

  // property indices
  int m_widthProp;
  int m_heightProp;
  int m_compressionProp;
  int m_defaultCompressionProp;
  int m_fpsProp;
};

}  // namespace wpi::cs
