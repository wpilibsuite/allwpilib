// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <cassert>
#include <string_view>

#include "wpi/util/function_ref.hpp"

namespace wpi::util {
class raw_ostream;
}  // namespace wpi::util

namespace wpi::nt::net {

class WireConnection {
 public:
  virtual ~WireConnection() = default;

  virtual unsigned int GetVersion() const = 0;

  /** Returns whether the outgoing budget has room for a heartbeat. */
  virtual bool CanSendPing() const { return true; }

  virtual void SendPing(uint64_t time) = 0;

  virtual bool Ready() const = 0;

  // A maximum-size client send needs both the original 2 MiB payload and
  // its masked copy. Allow another 4 KiB for buffer rounding and framing.
  static constexpr size_t MAX_OUTGOING_BYTES = 4 * 1024 * 1024 + 4096;

  /** Reserves outgoing bytes, crediting a replaced payload before checking. */
  [[nodiscard]]
  bool ReserveOutgoing(size_t bytes, size_t replaced = 0) {
    assert(replaced <= m_outgoingBytes);
    if (m_overflow) {
      return false;
    }
    if (bytes > MAX_OUTGOING_BYTES - (m_outgoingBytes - replaced)) {
      m_overflow = true;
      Disconnect("outgoing queue full");
      return false;
    }
    m_outgoingBytes = m_outgoingBytes - replaced + bytes;
    return true;
  }

  /** Releases the bytes of messages accepted by the transport. */
  void ReleaseOutgoing(size_t bytes) {
    assert(bytes <= m_outgoingBytes);
    m_outgoingBytes -= bytes;
  }

  /** Returns the number of outstanding bytes charged to this connection. */
  size_t GetOutgoingSize() const { return m_outgoingBytes; }

  /** Returns whether the outgoing limit forced a disconnect. */
  bool OutgoingOverflow() const { return m_overflow; }

  // These return <0 on error, 0 on success. On buffer full, a positive number
  // is is returned indicating the number of previous messages (including this
  // call) that were NOT sent, e.g. 1 if just this call to WriteText or
  // WriteBinary was not sent, 2 if the this call and the *previous* call were
  // not sent.
  [[nodiscard]]
  virtual int WriteText(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) = 0;
  [[nodiscard]]
  virtual int WriteBinary(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) = 0;

  // Flushes any pending buffers. Return value equivalent to
  // WriteText/WriteBinary (e.g. 1 means the last WriteX call was not sent).
  [[nodiscard]]
  virtual int Flush() = 0;

  // These immediately send the data even if the buffer is full.
  virtual void SendText(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) = 0;
  virtual void SendBinary(
      wpi::util::function_ref<void(wpi::util::raw_ostream& os)> writer) = 0;

  virtual int64_t GetLastFlushTime() const = 0;  // in nanoseconds

  // Gets the timestamp of the last incoming data
  virtual uint64_t GetLastReceivedTime() const = 0;  // in milliseconds

  virtual void StopRead() = 0;
  virtual void StartRead() = 0;

  virtual void Disconnect(std::string_view reason) = 0;

 private:
  size_t m_outgoingBytes = 0;
  bool m_overflow = false;
};

}  // namespace wpi::nt::net
