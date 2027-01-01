// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "wpi/net/WebSocket.hpp"
#include "wpi/net/uv/AsyncFunction.hpp"
#include "wpi/net/uv/Buffer.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Tcp.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/json.hpp"

namespace wpilibws {

class WebServerClientTest {
 public:
  using BufferPool = wpi::net::uv::SimpleBufferPool<4>;
  using LoopFunc = std::function<void()>;
  using UvExecFunc = wpi::net::uv::AsyncFunction<void(LoopFunc)>;

  explicit WebServerClientTest(wpi::net::uv::Loop& loop) : m_loop(loop) {}
  WebServerClientTest(const WebServerClientTest&) = delete;
  WebServerClientTest& operator=(const WebServerClientTest&) = delete;

  bool Initialize();
  void AttemptConnect();

  void SendMessage(const wpi::util::json& msg);
  /** Takes all messages received so far on the event loop. */
  std::vector<wpi::util::json> TakeMessages();
  bool IsConnectedWS() { return m_ws_connected; }

 private:
  void InitializeWebSocket(const std::string& host, int port,
                           const std::string& uri);

  bool m_tcp_connected = false;
  std::shared_ptr<wpi::net::uv::Timer> m_connect_timer;
  int m_connect_attempts = 0;
  wpi::net::uv::Loop& m_loop;
  std::shared_ptr<wpi::net::uv::Tcp> m_tcp_client;
  std::vector<wpi::util::json> m_messages;

  bool m_ws_connected = false;
  std::shared_ptr<wpi::net::WebSocket> m_websocket;
  std::shared_ptr<UvExecFunc> m_exec;
  std::unique_ptr<BufferPool> m_buffers;
  std::mutex m_buffers_mutex;
};

}  // namespace wpilibws
