// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wpi::util {
class json;
}  // namespace wpi::util

namespace wpi::nt {
class PubSubOptionsImpl;
class Value;
}  // namespace wpi::nt

namespace wpi::nt::net {

class ClientMessageHandler {
 public:
  virtual ~ClientMessageHandler() = default;

  virtual void ClientPublish(int pubuid, std::string_view name,
                             std::string_view typeStr,
                             const wpi::util::json& properties,
                             const PubSubOptionsImpl& options) = 0;
  virtual void ClientUnpublish(int pubuid) = 0;
  virtual void ClientSetProperties(std::string_view name,
                                   const wpi::util::json& update) = 0;
  virtual void ClientSubscribe(int subuid,
                               std::span<const std::string> topicNames,
                               const PubSubOptionsImpl& options) = 0;
  virtual void ClientUnsubscribe(int subuid) = 0;

  /**
   * Submits a value for a client publisher.
   *
   * @param pubuid Publisher ID.
   * @param value Value to submit.
   * @return True if the handler accepted this value for publication.
   */
  virtual bool ClientSetValue(int pubuid, const Value& value) = 0;
};

class ServerMessageHandler {
 public:
  virtual ~ServerMessageHandler() = default;
  virtual int ServerAnnounce(std::string_view name, int id,
                             std::string_view typeStr,
                             const wpi::util::json& properties,
                             std::optional<int> pubuid) = 0;
  virtual void ServerUnannounce(std::string_view name, int id) = 0;
  virtual void ServerPropertiesUpdate(std::string_view name,
                                      const wpi::util::json& update,
                                      bool ack) = 0;
  virtual void ServerSetValue(int topicuid, const Value& value) = 0;
};

}  // namespace wpi::nt::net
