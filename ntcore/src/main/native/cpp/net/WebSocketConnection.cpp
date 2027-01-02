// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "WebSocketConnection.hpp"

#include <algorithm>
#include <bit>
#include <span>

#include "wpi/net/WebSocket.hpp"
#include "wpi/net/raw_uv_ostream.hpp"
#include "wpi/util/Endian.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/SpanExtras.hpp"
#include "wpi/util/raw_ostream.hpp"
#include "wpi/util/timestamp.hpp"

using namespace wpi::nt;
using namespace wpi::nt::net;

// MTU - assume Ethernet, IPv6, TCP; does not include WS frame header (max 10)
static constexpr size_t MTU = 1500 - 40 - 20;
static constexpr size_t ALLOC_SIZE = MTU - 10;
// leave enough room for a "typical" message size so we don't create lots of
// fragmented frames
static constexpr size_t NEW_FRAME_THRESHOLD_BYTES = ALLOC_SIZE - 50;
static constexpr size_t FLUSH_THRESHOLD_FRAMES = 32;
static constexpr size_t FLUSH_THRESHOLD_BYTES = 16384;
#ifndef __SANITIZE_ADDRESS__
static constexpr size_t MAX_POOL_SIZE = 32;
#endif

class WebSocketConnection::Stream final : public wpi::util::raw_ostream {
 public:
  explicit Stream(WebSocketConnection& conn) : m_conn{conn} {
    auto& buf = conn.m_bufs.back();
    SetBuffer(buf.base, ALLOC_SIZE);
    SetNumBytesInBuffer(buf.len);
  }

  ~Stream() final {
    m_disableAlloc = true;
    flush();
  }

 private:
  size_t preferred_buffer_size() const final { return 0; }
  void write_impl(const char* data, size_t len) final;
  uint64_t current_pos() const final { return m_conn.m_framePos; }

  WebSocketConnection& m_conn;
  bool m_disableAlloc = false;
};

void WebSocketConnection::Stream::write_impl(const char* data, size_t len) {
  if (data == m_conn.m_bufs.back().base) {
    // flush_nonempty() case
    size_t amt = len - m_conn.m_bufs.back().len;
    WPI_DEBUG4(m_conn.m_logger, "conn: writing {} bytes (nonempty)", amt);
    m_conn.m_bufs.back().len = len;
    m_conn.m_framePos += amt;
    m_conn.m_written += amt;
    if (!m_disableAlloc) {
#ifdef NT_ENABLE_WS_FRAG
      m_conn.m_frames.back().opcode &= ~wpi::net::WebSocket::FLAG_FIN;
      m_conn.StartFrame(wpi::net::WebSocket::Frame::FRAGMENT);
#else
      m_conn.m_bufs.emplace_back(m_conn.AllocBuf());
      m_conn.m_bufs.back().len = 0;
      ++m_conn.m_frames.back().end;
#endif
      SetBuffer(m_conn.m_bufs.back().base, ALLOC_SIZE);
    }
    return;
  }

  bool updateBuffer = false;
  while (len > 0) {
    auto& buf = m_conn.m_bufs.back();
    assert(buf.len <= ALLOC_SIZE);
    size_t amt = (std::min)(static_cast<int>(ALLOC_SIZE - buf.len),
                            static_cast<int>(len));
    if (amt > 0) {
      WPI_DEBUG4(m_conn.m_logger, "conn: writing {} bytes", amt);
      std::memcpy(buf.base + buf.len, data, amt);
      buf.len += amt;
      m_conn.m_framePos += amt;
      m_conn.m_written += amt;
      data += amt;
      len -= amt;
    }
    if (buf.len >= ALLOC_SIZE && (len > 0 || !m_disableAlloc)) {
#ifdef NT_ENABLE_WS_FRAG
      // fragment the current frame and start a new one
      m_conn.m_frames.back().opcode &= ~wpi::net::WebSocket::FLAG_FIN;
      m_conn.StartFrame(wpi::net::WebSocket::Frame::FRAGMENT);
#else
      m_conn.m_bufs.emplace_back(m_conn.AllocBuf());
      m_conn.m_bufs.back().len = 0;
      ++m_conn.m_frames.back().end;
#endif
      updateBuffer = true;
    }
  }

  if (updateBuffer) {
    SetBuffer(m_conn.m_bufs.back().base, ALLOC_SIZE);
  }
}

WebSocketConnection::WebSocketConnection(wpi::net::WebSocket& ws,
                                         unsigned int version,
                                         wpi::util::Logger& logger)
    : m_ws{ws}, m_logger{logger}, m_version{version} {}

WebSocketConnection::~WebSocketConnection() {
  for (auto&& buf : m_bufs) {
    buf.Deallocate();
  }
  for (auto&& buf : m_buf_pool) {
    buf.Deallocate();
  }
}

size_t WebSocketConnection::GetPingSize() const {
  return ALLOC_SIZE + 1 + m_ws.GetFrameAllocationSize(8);
}

bool WebSocketConnection::CanSendPing() const {
  return GetPingSize() <= MAX_OUTGOING_BYTES - GetOutgoingSize();
}

void WebSocketConnection::SendPing(uint64_t time) {
  WPI_DEBUG4(m_logger, "conn: sending ping {}", time);
  size_t bytes = GetPingSize();
  if (!ReserveOutgoing(bytes)) {
    return;
  }
  auto buf = AllocBuf();
  buf.len = 8;
  wpi::util::support::endian::write64<std::endian::native>(buf.base, time);
  m_ws.SendPing({buf},
                [selfweak = weak_from_this(), bytes](auto bufs, auto err) {
                  if (auto self = selfweak.lock()) {
                    self->ReleaseOutgoing(bytes);
                    self->m_err = err;
                    self->ReleaseBufs(bufs);
                  } else {
                    for (auto&& buf : bufs) {
                      buf.Deallocate();
                    }
                  }
                });
}

void WebSocketConnection::StartFrame(uint8_t opcode) {
  WPI_DEBUG4(m_logger, "conn: starting frame {}",
             static_cast<unsigned int>(opcode));
  m_frames.emplace_back(opcode, m_bufs.size(), m_bufs.size() + 1);
  m_bufs.emplace_back(AllocBuf());
  m_bufs.back().len = 0;
}

void WebSocketConnection::FinishText() {
  assert(!m_bufs.empty());
  auto& buf = m_bufs.back();
  assert(buf.len < (ALLOC_SIZE + 1));  // safe because we alloc one more byte
  buf.base[buf.len++] = ']';
}

int WebSocketConnection::Write(
    State kind,
    wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) {
  bool first = false;
  if (m_state != kind ||
      (m_state == kind && m_framePos >= NEW_FRAME_THRESHOLD_BYTES)) {
    // start a new frame
    if (m_state == TEXT) {
      FinishText();
    }
    m_state = kind;
    if (!m_frames.empty()) {
      m_frames.back().opcode |= wpi::net::WebSocket::FLAG_FIN;
    }
    StartFrame(m_state == TEXT ? wpi::net::WebSocket::Frame::TEXT
                               : wpi::net::WebSocket::Frame::BINARY);
    m_framePos = 0;
    first = true;
  }
  {
    Stream os{*this};
    if (kind == TEXT) {
      os << (first ? '[' : ',');
    }
    WPI_DEBUG4(m_logger, "writing");
    writer(os);
  }
  ++m_frames.back().count;
  if (m_frames.size() > FLUSH_THRESHOLD_FRAMES ||
      m_written >= FLUSH_THRESHOLD_BYTES) {
    return Flush();
  }
  return 0;
}

int WebSocketConnection::Flush() {
  WPI_DEBUG4(m_logger, "conn: flushing");
  m_lastFlushTime = wpi::util::Now();
  if (m_state == EMPTY) {
    return 0;
  }
  if (m_state == TEXT) {
    FinishText();
  }
  m_state = EMPTY;
  m_written = 0;

  if (m_frames.empty()) {
    return 0;
  }
  m_frames.back().opcode |= wpi::net::WebSocket::FLAG_FIN;

  // convert internal frames into WS frames
  m_ws_frames.clear();
  m_ws_frames.reserve(m_frames.size());
  for (auto&& frame : m_frames) {
    m_ws_frames.emplace_back(
        frame.opcode,
        std::span{m_bufs}.subspan(frame.start, frame.end - frame.start));
  }

  auto unsentFrames = m_ws.TrySendFrames(
      m_ws_frames, [selfweak = weak_from_this()](auto bufs, auto err) {
        if (auto self = selfweak.lock()) {
          self->m_err = err;
          self->ReleaseBufs(bufs);
        } else {
          for (auto&& buf : bufs) {
            buf.Deallocate();
          }
        }
      });
  m_ws_frames.clear();
  if (m_err) {
    m_frames.clear();
    m_bufs.clear();
    return m_err.code();
  }

  int count = 0;
  for (auto&& frame :
       wpi::util::take_back(std::span{m_frames}, unsentFrames.size())) {
    ReleaseBufs(
        std::span{m_bufs}.subspan(frame.start, frame.end - frame.start));
    count += frame.count;
  }
  m_frames.clear();
  m_bufs.clear();
  return count;
}

void WebSocketConnection::Send(
    uint8_t opcode,
    wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) {
  if (OutgoingOverflow()) {
    return;
  }
  wpi::util::SmallVector<wpi::net::uv::Buffer, 4> bufs;
  wpi::net::raw_uv_ostream os{bufs, [this] { return AllocBuf(); }};
  if (opcode == wpi::net::WebSocket::Frame::TEXT) {
    os << '[';
  }
  writer(os);
  if (opcode == wpi::net::WebSocket::Frame::TEXT) {
    os << ']';
  }
  // SendFrames retains our buffers and the serializer's own storage until
  // completion, even when the socket is busy.
  size_t bytes =
      bufs.size() * (ALLOC_SIZE + 1) + m_ws.GetFrameAllocationSize(os.tell());
  if (!ReserveOutgoing(bytes)) {
    ReleaseBufs(bufs);
    return;
  }
  wpi::net::WebSocket::Frame frame{opcode, os.bufs()};
  WPI_DEBUG4(m_logger, "Send({})", static_cast<uint8_t>(opcode));
  m_ws.SendFrames({{frame}},
                  [selfweak = weak_from_this(), bytes](auto bufs, auto) {
                    if (auto self = selfweak.lock()) {
                      self->ReleaseOutgoing(bytes);
                      self->ReleaseBufs(bufs);
                    } else {
                      for (auto&& buf : bufs) {
                        buf.Deallocate();
                      }
                    }
                  });
}

void WebSocketConnection::Disconnect(std::string_view reason) {
  m_reason = reason;
  m_ws.Fail(1001, reason);
}

wpi::net::uv::Buffer WebSocketConnection::AllocBuf() {
  if (!m_buf_pool.empty()) {
    auto buf = m_buf_pool.back();
    m_buf_pool.pop_back();
    buf.len = ALLOC_SIZE + 1;
    return buf;
  }
  return wpi::net::uv::Buffer::Allocate(ALLOC_SIZE + 1);  // leave space for ']'
}

void WebSocketConnection::ReleaseBufs(std::span<wpi::net::uv::Buffer> bufs) {
#ifdef __SANITIZE_ADDRESS__
  size_t numToPool = 0;
#else
  size_t numToPool = (std::min)(bufs.size(), MAX_POOL_SIZE - m_buf_pool.size());
  m_buf_pool.insert(m_buf_pool.end(), bufs.begin(), bufs.begin() + numToPool);
#endif
  for (auto&& buf : bufs.subspan(numToPool)) {
    buf.Deallocate();
  }
}
