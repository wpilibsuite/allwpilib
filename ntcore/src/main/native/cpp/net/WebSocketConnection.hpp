// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "WireConnection.hpp"
#include "wpi/net/WebSocket.hpp"
#include "wpi/net/uv/Buffer.hpp"
#include "wpi/net/uv/Stream.hpp"
#include "wpi/util/function_ref.hpp"

namespace wpi::util {
class Logger;
}  // namespace wpi::util

namespace wpi::nt::net {

class WebSocketConnection final
    : public WireConnection,
      public std::enable_shared_from_this<WebSocketConnection> {
 public:
  WebSocketConnection(wpi::net::WebSocket& ws, unsigned int version,
                      wpi::util::Logger& logger);
  ~WebSocketConnection() override;
  WebSocketConnection(const WebSocketConnection&) = delete;
  WebSocketConnection& operator=(const WebSocketConnection&) = delete;

  unsigned int GetVersion() const final { return m_version; }

  bool CanSendPing() const final;
  void SendPing(uint64_t time) final;

  bool Ready() const final { return !m_ws.IsWriteInProgress(); }

  int WriteText(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) final {
    return Write(TEXT, writer);
  }
  int WriteBinary(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) final {
    return Write(BINARY, writer);
  }
  int Flush() final;

  void SendText(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) final {
    Send(wpi::net::WebSocket::Frame::TEXT, writer);
  }
  void SendBinary(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) final {
    Send(wpi::net::WebSocket::Frame::BINARY, writer);
  }

  int64_t GetLastFlushTime() const final { return m_lastFlushTime; }

  uint64_t GetLastReceivedTime() const final {
    return m_ws.GetLastReceivedTime();
  }

  void StopRead() final {
    if (m_readActive) {
      m_ws.GetStream().StopRead();
      m_readActive = false;
    }
  }
  void StartRead() final {
    if (!m_readActive) {
      m_ws.GetStream().StartRead();
      m_readActive = true;
    }
  }

  void Disconnect(std::string_view reason) final;

  std::string_view GetDisconnectReason() const { return m_reason; }

 private:
  size_t GetPingSize() const;

  enum State { EMPTY, TEXT, BINARY };

  int Write(State kind,
            wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer);
  void Send(uint8_t opcode,
            wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer);

  void StartFrame(uint8_t opcode);
  void FinishText();
  wpi::net::uv::Buffer AllocBuf();
  void ReleaseBufs(std::span<wpi::net::uv::Buffer> bufs);

  wpi::net::WebSocket& m_ws;
  wpi::util::Logger& m_logger;
  bool m_readActive = true;

  class Stream;

  // Can't use WS frames directly as span could have dangling pointers
  struct Frame {
    Frame(uint8_t opcode, size_t start, size_t end)
        : start{start}, end{end}, opcode{opcode} {}
    size_t start;
    size_t end;
    unsigned int count = 0;
    uint8_t opcode;
  };
  std::vector<wpi::net::WebSocket::Frame> m_ws_frames;  // to reduce allocs
  std::vector<Frame> m_frames;
  std::vector<wpi::net::uv::Buffer> m_bufs;
  std::vector<wpi::net::uv::Buffer> m_buf_pool;
  size_t m_framePos = 0;
  size_t m_written = 0;
  wpi::net::uv::Error m_err;
  State m_state = EMPTY;
  std::string m_reason;
  int64_t m_lastFlushTime = 0;
  unsigned int m_version;
};

}  // namespace wpi::nt::net
