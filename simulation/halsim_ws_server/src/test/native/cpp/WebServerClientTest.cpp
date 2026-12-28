// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "WebServerClientTest.hpp"

#include <cstdio>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "wpi/net/raw_uv_ostream.hpp"
#include "wpi/net/uv/util.hpp"
#include "wpi/util/print.hpp"

static constexpr int TCP_CONNECT_ATTEMPT_TIMEOUT = 1000;

namespace uv = wpi::net::uv;

namespace wpilibws {

// Create Web Socket and specify event callbacks
void WebServerClientTest::InitializeWebSocket(const std::string& host, int port,
                                              const std::string& uri) {
  wpi::util::print("Will attempt to connect to: {}:{}{}\n", host, port, uri);
  m_websocket = wpi::net::WebSocket::CreateClient(
      *m_tcp_client.get(), uri, std::format("{}:{}", host, port));

  // Hook up events
  m_websocket->open.connect_extended([this](auto conn, auto) {
    conn.disconnect();
    m_buffers = std::make_unique<BufferPool>();

    m_exec = UvExecFunc::Create(m_tcp_client->GetLoop(),
                                [](auto out, LoopFunc func) {
                                  func();
                                  out.set_value();
                                });

    m_ws_connected = true;
    std::fputs("WebServerClientTest: WebSocket Connected\n", stderr);
  });

  m_websocket->text.connect([this](auto msg, bool) {
    auto j = wpi::util::json::parse(msg);
    if (!j) {
      auto err = std::format("JSON parse failed: {}", j.error());
      wpi::util::print(stderr, "{}\n", err);
      m_websocket->Fail(1003, err);
      return;
    }
    m_messages.emplace_back(std::move(*j));
  });

  m_websocket->closed.connect([this](uint16_t, auto) {
    if (m_ws_connected) {
      std::fputs("WebServerClientTest: Websocket Disconnected\n", stderr);
      m_ws_connected = false;
    }
  });
}

// Create tcp client, specify callbacks, and create timers for loop
bool WebServerClientTest::Initialize() {
  m_loop.error.connect([](uv::Error err) {
    wpi::util::print(stderr, "uv Error: {}\n", err.str());
  });

  m_tcp_client = uv::Tcp::Create(m_loop);
  if (!m_tcp_client) {
    std::fputs("ERROR: Could not create TCP Client\n", stderr);
    return false;
  }

  // Hook up TCP client events
  m_tcp_client->error.connect(
      [this, socket = m_tcp_client.get()](wpi::net::uv::Error err) {
        if (m_tcp_connected) {
          m_tcp_connected = false;
          m_connect_attempts = 0;
          m_loop.Stop();
          return;
        }

        // If we weren't previously connected, attempt a reconnection
        m_connect_timer->Start(uv::Timer::Time(TCP_CONNECT_ATTEMPT_TIMEOUT));
      });

  m_tcp_client->closed.connect(
      []() { std::fputs("TCP connection closed\n", stderr); });

  // Set up the connection timer
  m_connect_timer = uv::Timer::Create(m_loop);
  if (!m_connect_timer) {
    return false;
  }
  // Set up the timer to attempt connection
  m_connect_timer->timeout.connect([this] { AttemptConnect(); });
  m_connect_timer->Start(uv::Timer::Time(0));

  std::puts("WebServerClientTest Initialized");

  return true;
}

void WebServerClientTest::AttemptConnect() {
  m_connect_attempts++;
  wpi::util::print("Test Client Connection Attempt {}\n", m_connect_attempts);

  if (m_connect_attempts >= 5) {
    std::fputs("Test Client Timeout. Unable to connect\n", stderr);
    m_loop.Stop();
    return;
  }

  struct sockaddr_in dest;
  uv::NameToAddr("localhost", 3300, &dest);
  m_tcp_client->Connect(dest, [this]() {
    m_tcp_connected = true;
    InitializeWebSocket("localhost", 3300, "/wpilibws");
  });
}

void WebServerClientTest::SendMessage(const wpi::util::json& msg) {
  if (msg.empty()) {
    std::fputs("Message to send is empty\n", stderr);
    return;
  }

  wpi::util::SmallVector<uv::Buffer, 4> sendBufs;

  wpi::net::raw_uv_ostream os{sendBufs, [this]() -> uv::Buffer {
                                std::lock_guard lock(m_buffers_mutex);
                                return m_buffers->Allocate();
                              }};
  os << msg;

  // Call the websocket send function on the uv loop
  m_exec->Call([this, sendBufs]() mutable {
    m_websocket->SendText(sendBufs, [this](auto bufs, wpi::net::uv::Error err) {
      {
        std::lock_guard lock(m_buffers_mutex);
        m_buffers->Release(bufs);
      }
      if (err) {
        wpi::util::print(stderr, "{}\n", err.str());
        std::fflush(stderr);
      }
    });
  });
}

std::vector<wpi::util::json> WebServerClientTest::TakeMessages() {
  return std::exchange(m_messages, {});
}

}  // namespace wpilibws
