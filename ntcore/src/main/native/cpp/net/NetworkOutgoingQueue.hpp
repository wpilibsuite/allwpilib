// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <algorithm>
#include <concepts>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include "Message.hpp"
#include "WireConnection.hpp"
#include "WireEncoder.hpp"
#include "wpi/nt/NetworkTableValue.hpp"
#include "wpi/nt/ntcore_c.h"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/SmallVector.hpp"
#include "wpi/util/raw_ostream.hpp"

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

enum class ValueSendMode { DISABLED = 0, ALL, NORMAL, IMM };

template <NetworkMessage MessageType>
class NetworkOutgoingQueue {
  struct Message;

 public:
  // Keep the same representation and byte charge while an announcement waits.
  using DeferredValue = Message;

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

  /**
   * Sends a control message, returning false if the encoded message must
   * wait for the current batch to drain.
   */
  template <typename T>
  bool SendMessage(int id, T&& msg, size_t batchLimit = SIZE_MAX) {
    if (m_wire.OutgoingOverflow()) {
      return true;
    }
    auto encode = [&](auto& os) {
      if (!WireEncodeText(os, MessageType{std::forward<T>(msg)})) {
        os << "{}";
      }
    };
    size_t queued = m_wire.GetOutgoingSize();
    if (m_local && Empty() && batchLimit == SIZE_MAX) {
      m_wire.SendText(encode);
      return true;
    }

    // Store exactly what will be sent, including all strings and JSON. Keep
    // control messages ordered, since updates can carry acknowledgements.
    std::vector<char> text;
    wpi::util::raw_vector_ostream os{text};
    encode(os);
    // A large announcement's spare capacity can consume the next batch.
    if (text.capacity() > COALESCE_THRESHOLD ||
        queued + sizeof(Message) + text.capacity() > batchLimit) {
      text.shrink_to_fit();
    }
    if (queued && queued + sizeof(Message) + text.capacity() > batchLimit) {
      return false;
    }
    Message message{std::move(text), id};
    if (m_wire.ReserveOutgoing(message.Size())) {
      auto& info = GetInfo(id);
      // A later value must remain after this control message.
      info.valuePos = -1;
      m_queues[info.queueIndex].msgs.emplace_back(std::move(message));
    }
    return true;
  }

  /**
   * Returns whether to replace a queued value for this delivery mode.
   *
   * @param mode requested value delivery mode
   * @return True for latest-value delivery or under backpressure.
   */
  bool ShouldCoalesce(ValueSendMode mode) const {
    return mode == ValueSendMode::NORMAL ||
           (mode != ValueSendMode::IMM &&
            m_wire.GetOutgoingSize() >= COALESCE_THRESHOLD);
  }

  /**
   * Sends a value, returning false if it should be retried after a batch
   * drains. The soft limit applies to the representation actually queued.
   * The hard connection limit still applies to the first value in a batch.
   */
  bool SendValue(int id, const Value& value, ValueSendMode mode,
                 size_t batchLimit = SIZE_MAX) {
    if (m_wire.OutgoingOverflow()) {
      return true;
    }
    if ((m_local && Empty()) || (!m_local && mode == ValueSendMode::IMM)) {
      size_t queued = m_wire.GetOutgoingSize();
      if (queued && queued + value.size() > batchLimit) {
        return false;
      }
      auto encode = [&](auto& os) { EncodeValue(os, id, value); };
      if (batchLimit == SIZE_MAX) {
        m_wire.SendBinary(encode);
        return true;
      }
      // Snapshots can retry. Use the same nonblocking write as a remote
      // batch so a large loopback frame and its serializer buffers don't
      // consume the space reserved for an immediate live update.
      if (!m_wire.Ready()) {
        return false;
      }
      int unsent = m_wire.WriteBinary(encode);
      if (unsent == 0) {
        unsent = m_wire.Flush();
      }
      return unsent == 0;
    }
    if (mode == ValueSendMode::DISABLED) {
      return true;
    }

    auto& info = GetInfo(id);
    auto& msgs = m_queues[info.queueIndex].msgs;
    Message* replace = nullptr;
    // Coalesce values under backpressure before reaching the hard limit.
    if (ShouldCoalesce(mode) && info.valuePos != -1 &&
        static_cast<unsigned int>(info.valuePos) < msgs.size()) {
      auto& elem = msgs[info.valuePos];
      if (auto time = elem.ValueTime(); time && elem.id == id) {
        if (*time != 0 && value.time() < *time) {
          return true;
        }
        replace = &elem;
      }
    }
    size_t replaced = replace ? replace->Size() : 0;
    size_t queued = m_wire.GetOutgoingSize() - replaced;
    Message message{value, id, queued};
    if (queued && queued + message.Size() > batchLimit) {
      return false;
    }
    if (!m_wire.ReserveOutgoing(message.Size(), replaced)) {
      return true;
    }
    if (replace) {
      *replace = std::move(message);
    } else {
      info.valuePos = msgs.size();
      msgs.emplace_back(std::move(message));
    }
    return true;
  }

  /**
   * Transfers a previously reserved value after its announcement. Deferred
   * values have already been coalesced and charged to this connection.
   *
   * @param message the pending value to send
   */
  void SendDeferred(DeferredValue&& message) {
    if (m_wire.OutgoingOverflow()) {
      m_wire.ReleaseOutgoing(message.Size());
      return;
    }
    auto& info = GetInfo(message.id);
    auto& msgs = m_queues[info.queueIndex].msgs;
    info.valuePos = msgs.size();
    msgs.emplace_back(std::move(message));
  }

  /**
   * Queues a pending snapshot without replacing an earlier snapshot.
   *
   * Subsequent control messages must remain behind this value, including
   * on a loopback connection whose transport is still busy.
   *
   * @param id topic or publisher ID
   * @param value pending value
   */
  void QueueValue(int id, const Value& value) {
    Message message{value, id, m_wire.GetOutgoingSize()};
    if (m_wire.ReserveOutgoing(message.Size())) {
      auto& info = GetInfo(id);
      m_queues[info.queueIndex].msgs.emplace_back(std::move(message));
      info.valuePos = -1;
    }
  }

  void SendOutgoing(uint64_t curTimeMs, bool flush) {
    SendQueued(curTimeMs, flush);
  }

  /** Returns whether all queued messages have been accepted by the wire. */
  bool Empty() const {
    return std::all_of(m_queues.begin(), m_queues.end(),
                       [](const auto& queue) { return queue.msgs.empty(); });
  }

  /** Tries to free space immediately without changing periodic deadlines. */
  void Drain() { SendQueued(std::nullopt, true); }

  void SetTimeOffset(int64_t offsetNs) { m_timeOffsetNs = offsetNs; }
  int64_t GetTimeOffset() const { return m_timeOffsetNs; }

  WireConnection& m_wire;

 private:
  void SendQueued(std::optional<uint64_t> curTimeMs, bool flush) {
    if (m_wire.OutgoingOverflow() || m_wire.GetOutgoingSize() == 0) {
      return;
    }

    // rate limit frequency of transmissions for remote connections
    if (!m_local && curTimeMs && *curTimeMs < (m_lastSendMs + MIN_PERIOD_MS)) {
      return;
    }

    if (!m_wire.Ready()) {
      return;  // don't bother, still sending the last batch
    }

    // Loopback writes retry as soon as the wire is ready. Subscription
    // periods only delay remote queues.
    wpi::util::SmallVector<unsigned int, 16> queues;
    for (unsigned int i = 0; i < m_queues.size(); ++i) {
      if (!m_queues[i].msgs.empty() && (m_local || flush || !curTimeMs ||
                                        *curTimeMs >= m_queues[i].nextSendMs)) {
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
        if (auto text = std::get_if<std::vector<char>>(&it->msg)) {
          unsent = m_wire.WriteText(
              [&](auto& os) { os.write(text->data(), text->size()); });
        } else {
          unsent = m_wire.WriteBinary([&](auto& os) { WriteValue(os, *it); });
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
        m_wire.ReleaseOutgoing(msg.Size());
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
      if (unsent == 0 && curTimeMs && *curTimeMs >= queue.nextSendMs) {
        queue.nextSendMs += queue.periodMs;
        if (queue.nextSendMs < *curTimeMs) {
          queue.nextSendMs = *curTimeMs + queue.periodMs;
        }
      }
    }

    if (curTimeMs) {
      m_lastSendMs = *curTimeMs;
    }
  }

  using ValueMsg = typename MessageType::ValueMsg;

  void WriteValue(wpi::util::raw_ostream& os, const Message& message) {
    if (auto value = std::get_if<Value>(&message.msg)) {
      EncodeValue(os, message.id, *value);
    } else {
      const auto& data = std::get<EncodedValue>(message.msg).data;
      os.write(data.data(), data.size());
    }
  }

  void EncodeValue(wpi::util::raw_ostream& os, int id, const Value& value) {
    int64_t time = value.time();
    if constexpr (std::same_as<ValueMsg, ClientValueMsg>) {
      if (time != 0) {
        time += m_timeOffsetNs;
        // make sure resultant time isn't exactly 0
        if (time == 0) {
          time = 1;
        }
      }
    }
    WireEncodeBinary(os, id, time, value);
  }

  struct EncodedValue {
    int64_t time;
    std::vector<char> data;
  };

  struct Message {
    Message(std::vector<char>&& text, int id) : msg{std::move(text)}, id{id} {}

    Message(const Value& value, int id, size_t queued) : msg{value}, id{id} {
      // Several arrays in one frame can expand past the queue limit together.
      // Leave room for a full frame once decoded values use half the budget.
      // Only server timestamps are final here.
      if constexpr (std::same_as<ValueMsg, ServerValueMsg>) {
        if (queued + Size() >= WireConnection::MAX_OUTGOING_BYTES / 2 &&
            (value.IsIntegerArray() || value.IsBooleanArray() ||
             value.IsStringArray())) {
          EncodedValue encoded{value.time(), {}};
          wpi::util::raw_vector_ostream os{encoded.data};
          WireEncodeBinary(os, id, encoded.time, value);
          if (encoded.data.size() < value.size()) {
            encoded.data.shrink_to_fit();
            if (encoded.data.capacity() < value.size()) {
              msg = std::move(encoded);
            }
          }
        }
      }
    }

    std::optional<int64_t> ValueTime() const {
      if (auto value = std::get_if<Value>(&msg)) {
        return value->time();
      }
      if (auto encoded = std::get_if<EncodedValue>(&msg)) {
        return encoded->time;
      }
      return {};
    }

    size_t Size() const {
      if (auto value = std::get_if<Value>(&msg)) {
        return sizeof(Message) + value->size();
      }
      if (auto encoded = std::get_if<EncodedValue>(&msg)) {
        return sizeof(Message) + encoded->data.capacity();
      }
      return sizeof(Message) + std::get<std::vector<char>>(msg).capacity();
    }

    std::variant<Value, EncodedValue, std::vector<char>> msg;
    int id;
  };

  struct Queue {
    explicit Queue(uint32_t periodMs) : periodMs{periodMs} {}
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
  uint64_t m_lastSendMs{0};
  int64_t m_timeOffsetNs{0};
  unsigned int m_lastSetPeriodQueueIndex = 0;
  unsigned int m_lastSetPeriod = 100;
  bool m_local;

  static constexpr size_t COALESCE_THRESHOLD = 1024 * 1024;
};

}  // namespace wpi::nt::net
