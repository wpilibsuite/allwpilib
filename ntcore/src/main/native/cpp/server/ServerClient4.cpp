// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "ServerClient4.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "Log.hpp"
#include "net/WireDecoder.hpp"
#include "server/ServerStorage.hpp"
#include "server/ServerTopic.hpp"
#include "wpi/util/timestamp.hpp"

using namespace wpi::nt::server;

// Stop starting new snapshot items at a quarter of the budget. Keep the
// second half available for a full-size live update and its framing.
static constexpr size_t MAX_INITIAL_BYTES =
    wpi::nt::net::WireConnection::MAX_OUTGOING_BYTES / 2;
static constexpr size_t INITIAL_BATCH_BYTES = MAX_INITIAL_BYTES / 2;

ServerClient4::ServerClient4(std::string_view name, std::string_view connInfo,
                             bool local, net::WireConnection& wire,
                             SetPeriodicFunc setPeriodic,
                             ServerStorage& storage, int id,
                             wpi::util::Logger& logger)
    : ServerClient4Base{name,    connInfo, local, setPeriodic,
                        storage, id,       logger},
      m_wire{wire},
      m_ping{wire},
      m_incoming{logger},
      m_outgoing{wire, local} {
  // Even NT 4.0 loopback clients need a timer to resume deferred snapshots.
  m_setPeriodic(m_periodMs);

  // create client meta topics
  m_metaPub = storage.CreateMetaTopic(std::format("$clientpub${}", name));
  m_metaSub = storage.CreateMetaTopic(std::format("$clientsub${}", name));

  // update meta topics
  UpdateMetaClientPub();
  UpdateMetaClientSub();
}

bool ServerClient4::ProcessIncomingText(std::string_view data) {
  constexpr int MAX_IMM_PROCESSING = 10;
  bool queueWasEmpty = m_remaining.empty() && m_incoming.empty();
  // can't directly process, because we don't know how big it is
  WireDecodeText(data, m_incoming, m_logger);
  if (queueWasEmpty &&
      DoProcessIncomingMessages(m_incoming, MAX_IMM_PROCESSING) &&
      !m_disconnected) {
    m_wire.StopRead();
    return true;
  }
  return false;
}

bool ServerClient4::ProcessIncomingBinary(std::span<const uint8_t> data) {
  constexpr int MAX_IMM_PROCESSING = 10;
  // if we've already queued, keep queuing
  int count =
      m_remaining.empty() && m_incoming.empty() ? 0 : MAX_IMM_PROCESSING;
  while (!data.empty() && !m_disconnected) {
    // decode message
    int pubuid;
    Value value;
    std::string error;
    if (!net::WireDecodeBinary(&data, &pubuid, &value, &error, 0)) {
      m_wire.Disconnect(std::format("binary decode error: {}", error));
      break;
    }

    // respond to RTT ping
    if (pubuid == -1) {
      auto now = wpi::util::Now();
      DEBUG4("RTT ping from {}, responding with time={}", m_id, now);
      m_wire.SendBinary(
          [&](auto& os) { net::WireEncodeBinary(os, -1, now, value); });
      continue;
    }

    // handle value set
    if (++count < MAX_IMM_PROCESSING) {
      ClientSetValue(pubuid, value);
      if (!m_waitingForInitial) {
        continue;
      }
      count = MAX_IMM_PROCESSING;
    }
    m_incoming.ClientSetValue(pubuid, value);
  }
  if (count >= MAX_IMM_PROCESSING && !m_disconnected) {
    m_wire.StopRead();
    return true;
  }
  return false;
}

bool ServerClient4::CanProcessPublish(std::string_view name) {
  if (!HasPublishSpace()) {
    return false;
  }
  if (m_nextInitial != SIZE_MAX) {
    // Clients ignore their own publish acknowledgements when tracking
    // remote publishers. Deliver the earlier subscription announcement
    // separately, then make room for a second copy of the properties.
    if (auto topic = m_storage.GetTopic(name)) {
      auto it = topic->clients.find(this);
      if (it != topic->clients.end() && !it->second.announced &&
          !it->second.subscribers.empty()) {
        TrySendAnnounce(topic, std::nullopt, SIZE_MAX);
        return HasPublishSpace();
      }
    }
  }
  return true;
}

bool ServerClient4::HasPublishSpace() {
  // A publish needs an announcement containing the full topic properties.
  // Startup replay can deliver several batches before our first timer tick.
  if (m_wire.GetOutgoingSize() >= INITIAL_BATCH_BYTES) {
    m_outgoing.Drain();
    m_waitingForPublish = m_wire.GetOutgoingSize() >= INITIAL_BATCH_BYTES;
  }
  return !m_waitingForPublish && !m_disconnected;
}

void ServerClient4::MarkInitialPending(ServerTopic* topic) {
  // Keep only a cursor and a bit on the subscription. Deleting the topic
  // also deletes the bit, even if its ID is reused before we resume.
  topic->clients[this].initialPending = true;
  m_nextInitial = (std::min<size_t>)(m_nextInitial, topic->id);
}

bool ServerClient4::SendInitialAnnounce(ServerTopic* topic) {
  if (m_wire.GetOutgoingSize() >= INITIAL_BATCH_BYTES ||
      !TrySendAnnounce(topic, std::nullopt, MAX_INITIAL_BYTES)) {
    MarkInitialPending(topic);
    return false;
  }
  return true;
}

bool ServerClient4::SendInitialValue(ServerTopic* topic) {
  if (topic->clients[this].eventsPending) {
    MarkInitialPending(topic);
    return false;
  }
  if (m_disconnected ||
      (!topic->clients[this].announced && !SendInitialAnnounce(topic))) {
    return false;
  }
  if (m_wire.GetOutgoingSize() >= INITIAL_BATCH_BYTES ||
      !m_outgoing.SendValue(topic->id, topic->lastValue,
                            net::ValueSendMode::ALL, MAX_INITIAL_BYTES)) {
    MarkInitialPending(topic);
    return false;
  }
  topic->clients[this].initialPending = false;
  return true;
}

void ServerClient4::DeferEvent(unsigned int id, const Value& value,
                               net::ValueSendMode mode) {
  auto& events = m_pendingEvents[id];
  size_t replaced = 0;
  if (!events.empty() && m_outgoing.ShouldCoalesce(mode)) {
    auto time = events.back().ValueTime();
    if (time && *time != 0 && value.time() < *time) {
      return;
    }
    replaced = events.back().Size();
  }
  OutgoingQueue::DeferredValue event{value, static_cast<int>(id),
                                     m_wire.GetOutgoingSize() - replaced};
  size_t bytes = event.Size();
  if (!m_wire.ReserveOutgoing(bytes, replaced)) {
    return;
  }
  m_pendingEventBytes = m_pendingEventBytes - replaced + bytes;
  if (replaced) {
    events.back() = std::move(event);
  } else {
    events.emplace_back(std::move(event));
  }
}

bool ServerClient4::TrySendDeferredAnnounce(ServerTopic* topic) {
  // Several topics' events can leave less than one frame free. Once the
  // queue drains, write directly and keep the events charged until accepted.
  return TrySendAnnounce(topic, std::nullopt, SIZE_MAX,
                         m_pendingEventBytes > MAX_INITIAL_BYTES);
}

bool ServerClient4::FinishEvents(unsigned int id, ServerTopic* topic) {
  auto it = m_pendingEvents.find(id);
  if (it == m_pendingEvents.end()) {
    return true;
  }
  auto mode =
      topic ? topic->clients[this].sendMode : net::ValueSendMode::DISABLED;
  if (topic && !topic->clients[this].subscribers.empty() &&
      !TrySendDeferredAnnounce(topic)) {
    return false;
  }
  if (topic) {
    topic->clients[this].eventsPending = false;
  }
  for (auto& event : it->second) {
    m_pendingEventBytes -= event.Size();
    if (mode != net::ValueSendMode::DISABLED && !m_disconnected) {
      m_outgoing.SendDeferred(std::move(event));
    } else {
      m_wire.ReleaseOutgoing(event.Size());
    }
  }
  m_pendingEvents.erase(it);
  return true;
}

void ServerClient4::ResumeInitialSend() {
  // Uncached events have no lastValue to recover. Give their announcement
  // the first empty batch, keeping the events charged until they move.
  while (!m_pendingEvents.empty() && !m_disconnected) {
    if (m_wire.GetOutgoingSize() != m_pendingEventBytes) {
      return;
    }
    auto id = m_pendingEvents.begin()->getFirst();
    if (!FinishEvents(id, m_storage.GetTopic(id))) {
      return;
    }
  }
  // A publish can only proceed once the held events drain. Keep the
  // remaining space for its reply instead of starting another snapshot.
  if (m_waitingForPublish) {
    return;
  }
  // Reads are paused on a co-publisher write. Give that topic the first
  // available space so unrelated topics cannot delay resuming the reader.
  if (m_waitingForInitial && !m_disconnected) {
    auto topic = m_storage.GetTopic(*m_waitingForInitial);
    if (topic && topic->clients[this].initialPending && topic->lastValue &&
        !SendInitialValue(topic)) {
      return;
    }
    m_waitingForInitial.reset();
  }
  while (m_nextInitial < m_storage.GetNumTopics()) {
    if (m_disconnected || m_wire.GetOutgoingSize() >= INITIAL_BATCH_BYTES) {
      return;
    }
    auto topic = m_storage.GetTopic(m_nextInitial++);
    if (!topic) {
      continue;
    }
    auto it = topic->clients.find(this);
    if (it == topic->clients.end() || !it->second.initialPending) {
      continue;
    }
    auto& tcd = it->second;
    tcd.initialPending = false;
    if (tcd.subscribers.empty()) {
      continue;
    }
    if (!SendInitialAnnounce(topic)) {
      return;
    }
    if (tcd.sendMode != net::ValueSendMode::DISABLED && topic->lastValue &&
        !SendInitialValue(topic)) {
      return;  // The cursor is back on this topic until the batch drains.
    }
  }
  m_nextInitial = SIZE_MAX;
}

void ServerClient4::SendValue(ServerTopic* topic, const Value& value,
                              net::ValueSendMode mode) {
  if (topic->id >= m_nextInitial) {
    auto& data = topic->clients[this];
    if (data.initialPending && !data.eventsPending) {
      // The cache can stand in for a coalesced value, but not for a
      // sendAll snapshot and the live changes that follow it.
      if (topic->cached && mode != net::ValueSendMode::IMM &&
          m_outgoing.ShouldCoalesce(mode)) {
        // The cache is still a live update if the topic disappears before
        // its initial announcement can be sent.
        data.liveValuePending = true;
        return;
      }
      data.eventsPending =
          !TrySendAnnounce(topic, std::nullopt, MAX_INITIAL_BYTES);
      if (m_local && !data.eventsPending) {
        // A snapshot can outlive its topic or cache. Keep its value and
        // following control messages in the same retryable queue.
        m_outgoing.QueueValue(topic->id, value);
        data.initialPending = false;
        return;
      }
    }
    if (data.eventsPending) {
      // After caching is enabled, sendAll still needs every event in order.
      // Only latest-value subscribers need a separate cached snapshot.
      data.initialPending = topic->cached && mode == net::ValueSendMode::NORMAL;
      if (!data.initialPending) {
        DeferEvent(topic->id, value, mode);
      }
      return;
    }
    data.initialPending = false;
  }
  if (!m_disconnected) {
    m_outgoing.SendValue(topic->id, value, mode);
  }
}

void ServerClient4::SendAnnounce(ServerTopic* topic,
                                 std::optional<int> pubuid) {
  if (!pubuid) {
    // A publisher replaying its topics can reach an existing subscriber
    // before its next send. Use the same batches as a new subscription.
    if (!SendInitialAnnounce(topic)) {
      topic->clients[this].creationPending = true;
    }
    return;
  }
  if (TrySendAnnounce(topic, pubuid, SIZE_MAX) && !m_disconnected &&
      topic->clients[this].eventsPending) {
    // Stage held events before the co-publisher's first write.
    FinishEvents(topic->id, topic);
    m_outgoing.Drain();
  }
}

bool ServerClient4::TrySendAnnounce(ServerTopic* topic,
                                    std::optional<int> pubuid,
                                    size_t batchLimit, bool directOnly) {
  // A publish always needs its own reply, even for an announced topic.
  if (m_disconnected || (topic->clients[this].announced && !pubuid)) {
    return true;
  }

  bool written = false;
  if (directOnly && !m_wire.Ready()) {
    return false;
  }
  if (directOnly ||
      (m_local && m_outgoing.Empty() &&
       (batchLimit == SIZE_MAX || m_wire.GetOutgoingSize() == 0))) {
    int unsent = m_wire.WriteText([&](auto& os) {
      net::WireEncodeAnnounce(os, topic->name, topic->id, topic->typeStr,
                              topic->properties, pubuid);
    });
    if (unsent == 0 && !m_disconnected) {
      unsent = m_wire.Flush();
    }
    if (unsent < 0 || m_disconnected) {
      return false;
    }
    written = unsent == 0;
    if (directOnly && !written) {
      return false;
    }
  }
  if (!written && !m_disconnected &&
      !m_outgoing.SendMessage(
          topic->id,
          net::AnnounceMsg{topic->name, static_cast<int>(topic->id),
                           topic->typeStr, pubuid, topic->properties},
          batchLimit)) {
    return false;
  }

  // A deferred announcement must not claim the ID or its transmission period.
  if (m_disconnected) {
    return true;
  }
  auto& data = topic->clients[this];
  if (!data.announced) {
    data.announced = true;
    data.creationPending = false;
    data.liveValuePending = false;
    if (!data.subscribers.empty()) {
      UpdatePeriod(data, topic);
    }
  }
  return true;
}

void ServerClient4::SendUnannounce(ServerTopic* topic) {
  auto& data = topic->clients[this];
  // A topic that predates the subscription may already have live events
  // waiting behind its initial announcement. Deliver them before ID reuse.
  bool hasEvents = (data.eventsPending || data.liveValuePending) &&
                   data.sendMode != net::ValueSendMode::DISABLED;
  if (!m_disconnected && !data.announced &&
      (data.creationPending || hasEvents)) {
    m_outgoing.Drain();
    if (m_wire.GetOutgoingSize() != m_pendingEventBytes ||
        !TrySendDeferredAnnounce(topic)) {
      // An unannounced snapshot can still be cancelled if a blocked wire
      // has no room for its announcement. Live creations must be queued.
      TrySendAnnounce(topic, std::nullopt,
                      data.creationPending
                          ? SIZE_MAX
                          : net::WireConnection::MAX_OUTGOING_BYTES);
    }
  }
  FinishEvents(topic->id, data.announced ? topic : nullptr);
  if (m_disconnected || !data.announced) {
    return;
  }
  if (data.initialPending && data.sendMode != net::ValueSendMode::DISABLED &&
      topic->lastValue) {
    if (m_wire.GetOutgoingSize() > MAX_INITIAL_BYTES) {
      m_outgoing.Drain();
    }
    if (m_local) {
      m_outgoing.QueueValue(topic->id, topic->lastValue);
    } else {
      m_outgoing.SendValue(topic->id, topic->lastValue,
                           net::ValueSendMode::ALL);
    }
    if (m_disconnected) {
      return;
    }
  }

  // Leave room for the unannounce after staging the announcement and values.
  if (m_wire.GetOutgoingSize() > MAX_INITIAL_BYTES) {
    m_outgoing.Drain();
  }

  if (m_local && m_outgoing.Empty()) {
    int unsent = m_wire.WriteText([&](auto& os) {
      net::WireEncodeUnannounce(os, topic->name, topic->id);
    });
    if (unsent < 0 || m_disconnected) {
      return;  // error
    }
    if (unsent == 0 && (m_wire.Flush() <= 0 || m_disconnected)) {
      return;
    }
  }
  m_outgoing.SendMessage(
      topic->id, net::UnannounceMsg{topic->name, static_cast<int>(topic->id)});
  m_outgoing.EraseId(topic->id);
}

void ServerClient4::SendPropertiesUpdate(ServerTopic* topic,
                                         const wpi::util::json& update,
                                         bool ack) {
  if (m_disconnected) {
    return;
  }

  if (m_local && m_outgoing.Empty()) {
    int unsent = m_wire.WriteText([&](auto& os) {
      net::WireEncodePropertiesUpdate(os, topic->name, update, ack);
    });
    if (unsent < 0 || m_disconnected) {
      return;  // error
    }
    if (unsent == 0 && (m_wire.Flush() <= 0 || m_disconnected)) {
      return;
    }
  }
  m_outgoing.SendMessage(topic->id,
                         net::PropertiesUpdateMsg{topic->name, update, ack});
}

bool ServerClient4::SendOutgoing(uint64_t curTimeMs, bool flush) {
  bool waiting = m_waitingForInitial || m_waitingForPublish;
  size_t pending = m_pendingEventBytes;
  // Give a large deferred value a chance to use the empty queue before
  // the periodic ping reserves space.
  ResumeInitialSend();
  size_t queued = m_wire.GetOutgoingSize();
  if (m_wire.GetVersion() >= 0x0401) {
    if (!m_ping.Send(curTimeMs, [this] { m_outgoing.Drain(); }) ||
        m_disconnected) {
      return false;
    }
  }
  // Staggered slow queues may never be empty at the same time. If the
  // snapshot ran out of room, drain them early to let it make progress.
  m_outgoing.SendOutgoing(
      curTimeMs, flush || m_waitingForPublish || m_nextInitial != SIZE_MAX);
  // Check before refilling the batch. A loopback write may keep its
  // bytes charged until the next tick even after its events are sent.
  bool drained = m_wire.GetOutgoingSize() < queued ||
                 (m_local && m_pendingEventBytes < pending);
  if (m_nextInitial != SIZE_MAX) {
    // Resume held events even for a paused publisher. Live updates may
    // refill the queue before every periodic send.
    ResumeInitialSend();
  }
  if (m_waitingForPublish) {
    m_waitingForPublish = m_wire.GetOutgoingSize() >= INITIAL_BATCH_BYTES;
  }
  if (!waiting || m_disconnected) {
    return false;
  }
  bool resume = !m_waitingForInitial && !m_waitingForPublish;
  // Pongs cannot be read while paused. Give each successful drain and
  // the eventual read restart a fresh window, but still time out a stall.
  if (drained || resume) {
    m_ping.ResetTimeout(curTimeMs);
  }
  return resume;
}

void ServerClient4::UpdatePeriod(TopicClientData& tcd, ServerTopic* topic) {
  // Only announced topics get an unannounce that erases the queue ID.
  // Wait until the first announcement to register a deferred subscription.
  if (!tcd.announced) {
    if (tcd.subscribers.empty()) {
      tcd.creationPending = false;
    }
    return;
  }
  // Pending messages still need to drain after the last unsubscribe.
  uint32_t period = PubSubOptionsImpl::DEFAULT_PERIODIC_MS;
  if (!tcd.subscribers.empty()) {
    period = net::CalculatePeriod(tcd.subscribers,
                                  [](auto& x) { return x->GetPeriodMs(); });
  }
  DEBUG4("updating {} period to {} ms", topic->name, period);
  m_outgoing.SetPeriod(topic->id, period);
}
