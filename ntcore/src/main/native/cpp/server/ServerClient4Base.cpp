// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "ServerClient4Base.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "Log.hpp"
#include "server/ServerImpl.hpp"
#include "server/ServerPublisher.hpp"
#include "wpi/util/SpanExtras.hpp"

using namespace wpi::nt::server;

void ServerClient4Base::ClientPublish(int pubuid, std::string_view name,
                                      std::string_view typeStr,
                                      const wpi::util::json& properties,
                                      const PubSubOptionsImpl& options) {
  DEBUG3("ClientPublish({}, {}, {}, {})", m_id, name, pubuid, typeStr);
  if (name.starts_with('$')) {
    WARN("client {} publish of reserved topic '{}' ignored", m_id, name);
    return;
  }
  // CreateTopic announces new topics, so check the pubuid first.
  auto publisherIt = m_publishers.find(pubuid);
  if (publisherIt != m_publishers.end()) {
    WARN("client {} duplicate publish of pubuid {}", m_id, pubuid);
    auto topic = publisherIt->getSecond()->GetTopic();
    if (topic->name == name) {
      SendAnnounce(topic, pubuid);
    }
    return;
  }

  auto topic = m_storage.CreateTopic(this, name, typeStr, properties);
  auto& publisher = m_publishers[pubuid];
  publisher = std::make_unique<ServerPublisher>(GetName(), topic, pubuid);
  topic->AddPublisher(this, publisher.get());
  m_storage.UpdateMetaTopicPub(topic);

  // respond with announce with pubuid to client
  DEBUG4("client {}: announce {} pubuid {} properties {}", m_id, topic->name,
         pubuid, properties.to_string());
  SendAnnounce(topic, pubuid);
}

void ServerClient4Base::ClientUnpublish(int pubuid) {
  DEBUG3("ClientUnpublish({}, {})", m_id, pubuid);
  auto publisherIt = m_publishers.find(pubuid);
  if (publisherIt == m_publishers.end()) {
    return;  // nothing to do
  }
  auto publisher = publisherIt->getSecond().get();
  auto topic = publisher->GetTopic();

  // remove publisher from topic
  topic->RemovePublisher(this, publisher);

  // remove publisher from client
  m_publishers.erase(publisherIt);

  // update meta data
  m_storage.UpdateMetaTopicPub(topic);

  // delete topic if no longer published
  if (!topic->IsPublished()) {
    m_storage.DeleteTopic(topic);
  }
}

void ServerClient4Base::ClientSetProperties(std::string_view name,
                                            const wpi::util::json& update) {
  DEBUG4("ClientSetProperties({}, {}, {})", m_id, name, update.to_string());
  ServerTopic* topic = m_storage.GetTopic(name);
  if (!topic || !topic->IsPublished()) {
    WARN(
        "server ignoring SetProperties({}) from client {} on unpublished topic "
        "'{}'; publish or set a value first",
        update.to_string(), m_id, name);
    return;  // nothing to do
  }
  if (topic->special) {
    WARN("server ignoring SetProperties({}) from client {} on meta topic '{}'",
         update.to_string(), m_id, name);
    return;  // nothing to do
  }
  m_storage.SetProperties(this, topic, update);
}

// FIXME: Remove when GCC 15 is available and pass span directly with no
// parentheses
static std::string join(std::span<const std::string> values) {
  std::string ret;
  bool isFirst = true;
  for (auto value : values) {
    if (isFirst) {
      isFirst = false;
      ret += std::format("\"{}\"", value);
    } else {
      ret += std::format(", \"{}\"", value);
    }
  }
  return ret;
}

void ServerClient4Base::ClientSubscribe(int subuid,
                                        std::span<const std::string> topicNames,
                                        const PubSubOptionsImpl& options) {
  DEBUG4("ClientSubscribe({}, ({}), {})", m_id, join(topicNames), subuid);
  auto& sub = m_subscribers[subuid];
  bool replace = false;
  if (sub) {
    // replace subscription
    sub->Update(topicNames, options);
    replace = true;
  } else {
    // create
    sub = std::make_unique<ServerSubscriber>(GetName(), topicNames, subuid,
                                             options);
  }

  // update periodic sender (if not local)
  if (!m_local) {
    m_periodMs = net::UpdatePeriodCalc(m_periodMs, sub->GetPeriodMs());
    m_setPeriodic(m_periodMs);
  }

  // see if this immediately subscribes to any topics
  // for transmit efficiency, we want to batch announcements and values, so
  // send announcements in first loop and remember what we want to send in
  // second loop.
  std::vector<ServerTopic*> dataToSend;
  dataToSend.reserve(m_storage.GetNumTopics());
  m_storage.ForEachTopic([&](ServerTopic* topic) {
    auto tcdIt = topic->clients.find(this);
    bool removed = tcdIt != topic->clients.end() && replace &&
                   tcdIt->second.RemoveSubscriber(sub.get());

    // is client already subscribed?
    bool wasSubscribed =
        tcdIt != topic->clients.end() && !tcdIt->second.subscribers.empty();
    bool wasSubscribedValue =
        wasSubscribed ? tcdIt->second.sendMode != net::ValueSendMode::DISABLED
                      : false;

    bool added = false;
    if (sub->Matches(topic->name, topic->special)) {
      if (tcdIt == topic->clients.end()) {
        tcdIt = topic->clients.try_emplace(this).first;
      }
      tcdIt->second.AddSubscriber(sub.get());
      added = true;
    }

    if (added || removed) {
      UpdatePeriod(tcdIt->second, topic);
      m_storage.UpdateMetaTopicSub(topic);
    }

    // announce topic to client if not previously announced
    if (added && !removed && !wasSubscribed) {
      if (!SendInitialAnnounce(topic)) {
        return;
      }
    }

    // send last value
    if (added && !sub->GetOptions().topicsOnly && !wasSubscribedValue &&
        topic->lastValue) {
      dataToSend.emplace_back(topic);
    }
  });

  for (auto topic : dataToSend) {
    SendInitialValue(topic);
  }
}

bool ServerClient4Base::SendInitialAnnounce(ServerTopic* topic) {
  SendAnnounce(topic, std::nullopt);
  return true;
}

bool ServerClient4Base::SendInitialValue(ServerTopic* topic) {
  SendValue(topic, topic->lastValue, net::ValueSendMode::ALL);
  return true;
}

void ServerClient4Base::ClientUnsubscribe(int subuid) {
  DEBUG3("ClientUnsubscribe({}, {})", m_id, subuid);
  auto subIt = m_subscribers.find(subuid);
  if (subIt == m_subscribers.end() || !subIt->getSecond()) {
    return;  // nothing to do
  }
  auto sub = subIt->getSecond().get();

  // remove from topics
  m_storage.ForEachTopic([&](ServerTopic* topic) {
    auto tcdIt = topic->clients.find(this);
    if (tcdIt != topic->clients.end()) {
      if (tcdIt->second.RemoveSubscriber(sub)) {
        UpdatePeriod(tcdIt->second, topic);
        m_storage.UpdateMetaTopicSub(topic);
      }
    }
  });

  // delete it from client (future value sets will be ignored)
  m_subscribers.erase(subIt);

  // loop over all subscribers to update period
  if (!m_local) {
    m_periodMs = net::NetworkPing::PING_INTERVAL_MS;
    for (auto&& entry : m_subscribers) {
      m_periodMs =
          net::UpdatePeriodCalc(m_periodMs, entry.getSecond()->GetPeriodMs());
    }
    m_setPeriodic(m_periodMs);
  }
}

void ServerClient4Base::ClientSetValue(int pubuid, const Value& value) {
  DEBUG4("ClientSetValue({}, {})", m_id, pubuid);
  auto publisherIt = m_publishers.find(pubuid);
  if (publisherIt == m_publishers.end()) {
    WARN("unrecognized client {} pubuid {}, ignoring set", m_id, pubuid);
    return;  // ignore unrecognized pubuids
  }
  auto topic = publisherIt->getSecond().get()->GetTopic();
  auto& data = topic->clients[this];
  if (data.initialPending && data.sendMode != net::ValueSendMode::DISABLED) {
    // Stage the previous value within the snapshot budget before this
    // publisher replaces it. Never send the publisher its own write.
    if (topic->lastValue && !SendInitialValue(topic)) {
      m_waitingForInitial = topic->id;
      return;
    }
    data.initialPending = false;
  }
  m_storage.SetValue(this, topic, value);
}

bool ServerClient4Base::DoProcessIncomingMessages(
    net::ClientMessageQueue& queue, size_t max) {
  DEBUG4("ProcessIncomingMessage()");
  max = (std::min)(m_msgsBuf.size(), max);
  bool resumed = !m_remaining.empty();
  if (!resumed) {
    m_remaining =
        queue.ReadQueue(wpi::util::take_front(std::span{m_msgsBuf}, max));
  }
  auto msgs = wpi::util::take_front(m_remaining, max);

  // just map as a normal client into client=0 calls
  bool updatepub = false;
  bool updatesub = false;
  for (const auto& elem : msgs) {  // NOLINT
    if (m_disconnected) {
      return false;
    }
    // common case is value, so check that first
    if (auto msg = std::get_if<net::ClientValueMsg>(&elem.contents)) {
      ClientSetValue(msg->pubuid, msg->value);
      if (m_waitingForInitial) {
        break;
      }
    } else if (auto msg = std::get_if<net::PublishMsg>(&elem.contents)) {
      if (!CanProcessPublish(msg->name)) {
        break;
      }
      ClientPublish(msg->pubuid, msg->name, msg->typeStr, msg->properties,
                    msg->options);
      updatepub = true;
    } else if (auto msg = std::get_if<net::UnpublishMsg>(&elem.contents)) {
      ClientUnpublish(msg->pubuid);
      updatepub = true;
    } else if (auto msg = std::get_if<net::SetPropertiesMsg>(&elem.contents)) {
      ClientSetProperties(msg->name, msg->update);
    } else if (auto msg = std::get_if<net::SubscribeMsg>(&elem.contents)) {
      ClientSubscribe(msg->subuid, msg->topicNames, msg->options);
      updatesub = true;
    } else if (auto msg = std::get_if<net::UnsubscribeMsg>(&elem.contents)) {
      ClientUnsubscribe(msg->subuid);
      updatesub = true;
    }
    m_remaining = m_remaining.subspan(1);
  }
  if (updatepub && !m_disconnected) {
    UpdateMetaClientPub();
  }
  if (updatesub && !m_disconnected) {
    UpdateMetaClientSub();
  }

  return !m_remaining.empty() || resumed || msgs.size() == max;
}
