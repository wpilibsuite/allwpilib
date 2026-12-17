// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <algorithm>
#include <chrono>
#include <concepts>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "ClockEstimator.hpp"
#include "Message.hpp"
#include "WireConnection.hpp"
#include "WireEncoder.hpp"
#include "wpi/nt/NetworkTableValue.hpp"
#include "wpi/nt/ntcore_c.h"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/MathExtras.hpp"
#include "wpi/util/SmallVector.hpp"
#include "wpi/util/raw_ostream.hpp"
#include "wpi/util/timestamp.hpp"

namespace wpi::nt::net {

static constexpr uint32_t MIN_PERIOD_MS = 5;

inline uint32_t UpdatePeriodCalc(uint32_t period, uint32_t aPeriod) {
  uint32_t newPeriod;
  if (period == UINT32_MAX) {
    newPeriod = aPeriod;
  } else {
    newPeriod = std::gcd(period, aPeriod);
  }
  if (newPeriod < MIN_PERIOD_MS) {
    return MIN_PERIOD_MS;
  }
  return newPeriod;
}

template <typename T, typename F>
uint32_t CalculatePeriod(const T& container, F&& getPeriod) {
  uint32_t period = UINT32_MAX;
  for (auto&& item : container) {
    if (period == UINT32_MAX) {
      period = getPeriod(item);
    } else {
      period = std::gcd(period, getPeriod(item));
    }
  }
  if (period < MIN_PERIOD_MS) {
    return MIN_PERIOD_MS;
  }
  return period;
}

template <typename MessageType>
concept NetworkMessage =
    std::same_as<typename MessageType::ValueMsg, ServerValueMsg> ||
    std::same_as<typename MessageType::ValueMsg, ClientValueMsg>;

enum class ValueSendMode { DISABLED = 0, ALL, NORMAL };

template <NetworkMessage MessageType>
class NetworkOutgoingQueue {
 public:
  NetworkOutgoingQueue(WireConnection& wire, bool local)
      : m_wire{wire}, m_local{local} {
    m_queues.emplace_back(100);  // default queue is 100 ms period
  }

  void SetPeriod(int id, uint32_t periodMs) {
    // it's quite common to set a lot of things in a row with the same period
    unsigned int queueIndex;
    if (m_lastSetPeriod == periodMs) {
      queueIndex = m_lastSetPeriodQueueIndex;
    } else {
      // find and possibly create queue for this period
      auto it =
          std::find_if(m_queues.begin(), m_queues.end(),
                       [&](const auto& q) { return q.periodMs == periodMs; });
      if (it == m_queues.end()) {
        queueIndex = m_queues.size();
        m_queues.emplace_back(periodMs);
      } else {
        queueIndex = it - m_queues.begin();
      }
      m_lastSetPeriodQueueIndex = queueIndex;
      m_lastSetPeriod = periodMs;
    }

    GetInfo(id, queueIndex);
  }

  void EraseId(int id) {
    auto it = m_idMap.find(id);
    if (it == m_idMap.end()) {
      return;
    }
    auto& info = it->getSecond();
    if (m_queues[info.queueIndex].msgs.empty()) {
      m_idMap.erase(it);
      return;
    }
    // Stop coalescing immediately, but keep the queue location until the
    // unannounce/unpublish is sent. The ID may be reused before then.
    info.valuePos = -1;
    info.pendingErase = true;
  }

  template <typename T>
  void SendMessage(int id, T&& msg) {
    if (CanSendImmediately()) {
      m_wire.SendText([&](auto& os) {
        if (!WireEncodeText(os, MessageType{std::forward<T>(msg)})) {
          os << "{}";
        }
      });
    } else {
      m_queues[GetInfo(id).queueIndex].Append(id, std::forward<T>(msg));
      m_totalSize += sizeof(Message);
    }
  }

  void SendValue(int id, const Value& value, ValueSendMode mode) {
    if (CanSendImmediately()) {
      m_wire.SendBinary([&](auto& os) { EncodeValue(os, id, value); });
      return;
    }
    // backpressure by stopping sending all if the buffer is too full
    if (mode == ValueSendMode::ALL && m_totalSize >= OUTGOING_LIMIT) {
      mode = ValueSendMode::NORMAL;
    }
    switch (mode) {
      case ValueSendMode::DISABLED:  // do nothing
        break;
      case ValueSendMode::ALL: {  // append to outgoing
        auto& info = GetInfo(id);
        auto& queue = m_queues[info.queueIndex];
        info.valuePos = queue.msgs.size();
        queue.Append(id, ValueMsg{id, value});
        m_totalSize += sizeof(Message) + value.size();
        break;
      }
      case ValueSendMode::NORMAL: {
        // replace, or append if not present
        auto& info = GetInfo(id);
        auto& queue = m_queues[info.queueIndex];
        if (info.valuePos != -1 &&
            static_cast<unsigned int>(info.valuePos) < queue.msgs.size()) {
          auto& elem = queue.msgs[info.valuePos];
          if (auto m = std::get_if<ValueMsg>(&elem.msg.contents)) {
            // double-check handle, and only replace if timestamp newer
            if (elem.id == id) {
              if (m->value.time() == 0 || value.time() >= m->value.time()) {
                size_t oldSize = m->value.size();
                size_t newSize = value.size();
                m->value = value;
                AdjustValueSize(oldSize, newSize);
              }
              return;
            }
          }
        }
        info.valuePos = queue.msgs.size();
        queue.Append(id, ValueMsg{id, value});
        m_totalSize += sizeof(Message) + value.size();
        break;
      }
    }
  }

  void SendOutgoing(uint64_t curTimeMs, bool flush) {
    if (m_totalSize == 0) {
      return;  // nothing to do
    }

    // rate limit frequency of transmissions for remote connections
    if (!m_local && curTimeMs < (m_lastSendMs + MIN_PERIOD_MS)) {
      return;
    }

    if (!m_wire.Ready() || !CanSend()) {
      return;
    }

    // what queues are ready to send?
    wpi::util::SmallVector<unsigned int, 16> queues;
    for (unsigned int i = 0; i < m_queues.size(); ++i) {
      if (!m_queues[i].msgs.empty() &&
          (flush || curTimeMs >= m_queues[i].nextSendMs)) {
        queues.emplace_back(i);
      }
    }
    if (queues.empty()) {
      return;  // nothing needs to be sent yet
    }

    // Sort transmission order by what queue has been waiting the longest time.
    // XXX: byte-weighted fair queueing might be better, but is much more
    // complex to implement.
    std::sort(queues.begin(), queues.end(), [&](const auto& a, const auto& b) {
      return m_queues[a].nextSendMs < m_queues[b].nextSendMs;
    });

    for (unsigned int queueIndex : queues) {
      auto& queue = m_queues[queueIndex];
      auto& msgs = queue.msgs;
      auto it = msgs.begin();
      auto end = msgs.end();
      int unsent = 0;
      for (; it != end && unsent == 0; ++it) {
        if (auto m = std::get_if<ValueMsg>(&it->msg.contents)) {
          unsent = m_wire.WriteBinary(
              [&](auto& os) { EncodeValue(os, it->id, m->value); });
        } else {
          unsent = m_wire.WriteText([&](auto& os) {
            if (!WireEncodeText(os, it->msg)) {
              os << "{}";
            }
          });
        }
      }
      if (unsent < 0) {
        return;  // error
      }
      if (unsent == 0) {
        // finish writing any partial buffers
        unsent = m_wire.Flush();
        if (unsent < 0) {
          return;  // error
        }
      }
      int delta = it - msgs.begin() - unsent;
      for (auto&& msg : std::span{msgs}.subspan(0, delta)) {
        if (auto m = std::get_if<ValueMsg>(&msg.msg.contents)) {
          DecreaseTotalSize(sizeof(Message) + m->value.size());
        } else {
          DecreaseTotalSize(sizeof(Message));
        }
      }
      msgs.erase(msgs.begin(), it - unsent);
      m_idMap.remove_if([&](auto& kv) {
        auto& info = kv.getSecond();
        if (info.queueIndex != queueIndex) {
          return false;
        }
        if (info.pendingErase) {
          return msgs.empty();
        }
        info.valuePos = info.valuePos < delta ? -1 : info.valuePos - delta;
        return false;
      });

      // try to stay on periodic timing, unless it's falling behind current time
      if (unsent == 0) {
        queue.nextSendMs += queue.periodMs;
        if (queue.nextSendMs < curTimeMs) {
          queue.nextSendMs = curTimeMs + queue.periodMs;
        }
      }
    }

    m_lastSendMs = curTimeMs;
  }

  /** Sets the mapping applied at each value's local capture time. */
  void SetClock(const tsp::ClockModel& model) { m_clock = model; }
  /** @return The mapping used for this connection. */
  const tsp::ClockModel& GetClock() const { return m_clock; }

 public:
  WireConnection& m_wire;

 private:
  using ValueMsg = typename MessageType::ValueMsg;

  bool CanSend() const {
    if constexpr (std::same_as<ValueMsg, ClientValueMsg>) {
      // The local clock can advance past expiry before the UDP worker
      // reports STALE. Check the live clock, even if SetNow() is in use.
      return m_clock.IsValidAt(std::chrono::nanoseconds{wpi::util::Now()});
    }
    return true;
  }

  bool CanSendImmediately() const {
    if constexpr (std::same_as<ValueMsg, ClientValueMsg>) {
      // Loopback must wait for the clock and must not overtake a queued
      // publish or value, including after a partial write.
      return m_local && m_totalSize == 0 && CanSend();
    }
    return m_local;
  }

  void DecreaseTotalSize(size_t size) {
    if (size >= m_totalSize) {
      m_totalSize = 0;
    } else {
      m_totalSize -= size;
    }
  }

  void AdjustValueSize(size_t oldSize, size_t newSize) {
    if (newSize >= oldSize) {
      m_totalSize += newSize - oldSize;
    } else {
      DecreaseTotalSize(oldSize - newSize);
    }
  }

  void EncodeValue(wpi::util::raw_ostream& os, int id, const Value& value) {
    int64_t time = value.time();
    if constexpr (std::same_as<ValueMsg, ClientValueMsg>) {
      if (time != 0) {
        // Clamp an unrepresentable server timestamp instead of wrapping it
        // across the entire timestamp range.
        int64_t offset =
            m_clock.OffsetAt(std::chrono::nanoseconds{time}).count();
        if (wpi::util::AddOverflow(time, offset, time)) {
          time = offset > 0 ? INT64_MAX : INT64_MIN;
        }
        // make sure resultant time isn't exactly 0
        if (time == 0) {
          time = 1;
        }
      }
    }
    WireEncodeBinary(os, id, time, value, m_wire.GetVersion());
  }

  struct Message {
    Message() = default;
    template <typename T>
    Message(T&& msg, int id) : msg{std::forward<T>(msg)}, id{id} {}

    MessageType msg;
    int id;
  };

  struct Queue {
    explicit Queue(uint32_t periodMs) : periodMs{periodMs} {}
    template <typename T>
    void Append(NT_Handle handle, T&& msg) {
      msgs.emplace_back(std::forward<T>(msg), handle);
    }
    std::vector<Message> msgs;
    uint64_t nextSendMs = 0;
    uint32_t periodMs;
  };

  std::vector<Queue> m_queues;

  struct HandleInfo {
    unsigned int queueIndex = 0;
    int valuePos = -1;  // -1 if not in queue
    bool pendingErase = false;
  };

  HandleInfo& GetInfo(int id, std::optional<unsigned int> queueIndex = {}) {
    auto [it, created] = m_idMap.try_emplace(id);
    auto& info = it->getSecond();
    if (!queueIndex && !info.pendingErase) {
      return info;
    }

    // Reused IDs without an explicit period start on the default queue.
    // Move any unsent messages first so the new announce cannot pass them.
    auto dest = queueIndex.value_or(0);
    if (!created && info.queueIndex != dest) {
      MoveMessages(id, info, dest);
    }
    info.queueIndex = dest;
    info.pendingErase = false;
    return info;
  }

  void MoveMessages(int id, HandleInfo& info, unsigned int queueIndex) {
    auto& src = m_queues[info.queueIndex].msgs;
    auto& dst = m_queues[queueIndex].msgs;
    // Only the tracked value can be replaced. Earlier values may belong to
    // a previous topic that used the same ID.
    int valuePos = -1;
    auto out = src.begin();
    for (auto it = src.begin(); it != src.end(); ++it) {
      if (it->id == id) {
        if (info.valuePos == it - src.begin()) {
          valuePos = dst.size();
        }
        dst.emplace_back(std::move(*it));
        continue;
      }

      // Compact the source queue and update any shifted value positions.
      if (out != it) {
        auto other = m_idMap.find(it->id);
        if (other != m_idMap.end() &&
            other->getSecond().queueIndex == info.queueIndex &&
            other->getSecond().valuePos == it - src.begin()) {
          other->getSecond().valuePos = out - src.begin();
        }
        *out = std::move(*it);
      }
      ++out;
    }
    src.erase(out, src.end());
    info.valuePos = valuePos;
  }

  wpi::util::DenseMap<int, HandleInfo> m_idMap;
  size_t m_totalSize{0};
  uint64_t m_lastSendMs{0};
  tsp::ClockModel m_clock;
  unsigned int m_lastSetPeriodQueueIndex = 0;
  unsigned int m_lastSetPeriod = 100;
  bool m_local;

  // maximum total size of outgoing queues in bytes (approximate)
  static constexpr size_t OUTGOING_LIMIT = 1024 * 1024;
};

}  // namespace wpi::nt::net
