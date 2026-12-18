// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Message.hpp"
#include "MessageHandler.hpp"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/FastQueue.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi::util {
class Logger;
}  // namespace wpi::util

namespace wpi::nt::net {

class ClientMessageQueue {
 public:
  virtual ~ClientMessageQueue() = default;

  virtual std::span<ClientMessage> ReadQueue(std::span<ClientMessage> out) = 0;
  virtual void ClearQueue() = 0;
};

namespace detail {

template <size_t MaxValueSize, bool IsMutexed>
class ClientMessageQueueImpl final : public ClientMessageHandler,
                                     public ClientMessageQueue {
 public:
  static constexpr size_t BLOCK_SIZE = 64;

  explicit ClientMessageQueueImpl(wpi::util::Logger& logger)
      : m_logger{logger} {}

  bool empty() const { return m_queue.empty(); }

  // ClientMessageQueue - calls to these read the queue
  std::span<ClientMessage> ReadQueue(std::span<ClientMessage> out) final {
    std::scoped_lock lock{m_mutex};
    size_t count = 0;
    for (auto&& msg : out) {
      if (!m_queue.try_dequeue(msg)) {
        break;
      }
      if constexpr (MaxValueSize != 0) {
        if (auto* val = std::get_if<ClientValueMsg>(&msg.contents)) {
          m_valueSize.size -= sizeof(ClientMessage) + val->value.size();
          m_valueSize.errored = false;
        }
      }
      ++count;
    }
    return out.subspan(0, count);
  }

  void ClearQueue() final {
    std::scoped_lock lock{m_mutex};
    ClientMessage msg;
    while (m_queue.try_dequeue(msg)) {
    }
    if constexpr (MaxValueSize != 0) {
      m_valueSize.size = 0;
      m_valueSize.errored = false;
    }
  }

  // ClientMessageHandler - calls to these append to the queue
  void ClientPublish(int pubuid, std::string_view name,
                     std::string_view typeStr,
                     const wpi::util::json& properties,
                     const PubSubOptionsImpl& options) final {
    std::scoped_lock lock{m_mutex};
    m_queue.enqueue(ClientMessage{PublishMsg{
        pubuid, std::string{name}, std::string{typeStr}, properties, options}});
  }

  void ClientUnpublish(int pubuid) final {
    std::scoped_lock lock{m_mutex};
    m_queue.enqueue(ClientMessage{UnpublishMsg{pubuid}});
  }

  void ClientSetProperties(std::string_view name,
                           const wpi::util::json& update) final {
    std::scoped_lock lock{m_mutex};
    m_queue.enqueue(ClientMessage{SetPropertiesMsg{std::string{name}, update}});
  }

  void ClientSubscribe(int subuid, std::span<const std::string> topicNames,
                       const PubSubOptionsImpl& options) final {
    std::scoped_lock lock{m_mutex};
    m_queue.enqueue(ClientMessage{
        SubscribeMsg{subuid, {topicNames.begin(), topicNames.end()}, options}});
  }

  void ClientUnsubscribe(int subuid) final {
    std::scoped_lock lock{m_mutex};
    m_queue.enqueue(ClientMessage{UnsubscribeMsg{subuid}});
  }

  bool ClientSetValue(int pubuid, const Value& value) final {
    std::scoped_lock lock{m_mutex};
    if constexpr (MaxValueSize != 0) {
      size_t addedSize = sizeof(ClientMessage) + value.size();
      if (m_valueSize.size + addedSize > MaxValueSize &&
          addedSize <= MaxValueSize) {
        auto result = CoalesceValues(pubuid, value);
        if (result != CoalesceResult::APPEND) {
          return result == CoalesceResult::REPLACED;
        }
      }
      if (m_valueSize.size + addedSize > MaxValueSize) {
        if (!m_valueSize.errored) {
          WPI_ERROR(m_logger, "NT: dropping value set due to memory limits");
          m_valueSize.errored = true;
        }
        return false;
      }
    }
    if (!m_queue.enqueue(ClientMessage{ClientValueMsg{pubuid, value}})) {
      return false;
    }
    if constexpr (MaxValueSize != 0) {
      m_valueSize.size += sizeof(ClientMessage) + value.size();
    }
    return true;
  }

 private:
  enum class CoalesceResult { APPEND, REPLACED, OUTDATED };

  // A burst can fill the bounded queue between two network-thread reads.
  // Reclaim superseded values before dropping an update. Keep control
  // messages in order and never coalesce across publisher ID reuse.
  CoalesceResult CoalesceValues(int pubuid, const Value& value) {
    std::vector<ClientMessage> pending;
    pending.reserve(m_queue.size());
    wpi::util::DenseMap<int, size_t> positions;
    ClientMessage msg;
    while (m_queue.try_dequeue(msg)) {
      if (auto* val = std::get_if<ClientValueMsg>(&msg.contents)) {
        auto [it, inserted] =
            positions.try_emplace(val->pubuid, pending.size());
        if (!inserted) {
          auto& old =
              std::get<ClientValueMsg>(pending[it->getSecond()].contents);
          if (old.value.time() == 0 || val->value.time() >= old.value.time()) {
            std::swap(old.value, val->value);
          }
          m_valueSize.size -= sizeof(ClientMessage) + val->value.size();
          continue;
        }
      } else if (auto* unpub = std::get_if<UnpublishMsg>(&msg.contents)) {
        positions.erase(unpub->pubuid);
      } else if (auto* pub = std::get_if<PublishMsg>(&msg.contents)) {
        positions.erase(pub->pubuid);
      }
      pending.emplace_back(std::move(msg));
    }
    // A single large pending value may fill the budget on its own.
    auto result = CoalesceResult::APPEND;
    if (auto it = positions.find(pubuid); it != positions.end()) {
      auto& old =
          std::get<ClientValueMsg>(pending[it->getSecond()].contents).value;
      auto size = m_valueSize.size - old.size() + value.size();
      if (old.time() != 0 && value.time() < old.time()) {
        result = CoalesceResult::OUTDATED;
      } else if (size <= MaxValueSize) {
        old = value;
        m_valueSize.size = size;
        result = CoalesceResult::REPLACED;
      }
    }
    for (auto& item : pending) {
      m_queue.enqueue(std::move(item));
    }
    return result;
  }

  wpi::util::FastQueue<ClientMessage, BLOCK_SIZE> m_queue{BLOCK_SIZE - 1};
  wpi::util::Logger& m_logger;

  class NoMutex {
   public:
    void lock() {}
    void unlock() {}
  };
  [[no_unique_address]]
  std::conditional_t<IsMutexed, wpi::util::mutex, NoMutex> m_mutex;

  struct ValueSize {
    size_t size{0};
    bool errored{false};
  };
  struct Empty {};
  [[no_unique_address]]
  std::conditional_t<MaxValueSize != 0, ValueSize, Empty> m_valueSize;
};

}  // namespace detail

using LocalClientMessageQueue =
    detail::ClientMessageQueueImpl<2 * 1024 * 1024, true>;
using NetworkIncomingClientQueue = detail::ClientMessageQueueImpl<0, false>;

}  // namespace wpi::nt::net
