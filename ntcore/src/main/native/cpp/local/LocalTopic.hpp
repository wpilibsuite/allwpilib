// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <string>
#include <string_view>

#include "Handle.hpp"
#include "VectorSet.hpp"
#include "local/LocalDataLogger.hpp"
#include "local/LocalDataLoggerEntry.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/SmallVector.hpp"
#include "wpi/util/Synchronization.h"
#include "wpi/util/json.hpp"

namespace wpi::nt::local {

struct LocalDataLogger;
struct LocalEntry;
struct LocalMultiSubscriber;
struct LocalPublisher;
struct LocalSubscriber;

constexpr bool IsSpecial(std::string_view name) {
  return name.empty() ? false : name.front() == '$';
}

enum class ValueSource : uint8_t { LOCAL, REMOTE, PREVIOUS_REMOTE };

struct LocalTopic {
  static constexpr auto TYPE = Handle::TOPIC;

  LocalTopic(NT_Topic handle, std::string_view name)
      : handle{handle}, name{name}, special{IsSpecial(name)} {}

  bool Exists() const { return onNetwork || !localPublishers.empty(); }

  bool IsCached() const { return (m_flags & NT_UNCACHED) == 0; }

  // starts if publish is true, stops if false
  void StartStopDataLog(LocalDataLogger* logger, int64_t timestamp,
                        bool publish);
  void UpdateDataLogProperties();

  unsigned int GetFlags() const { return m_flags; }

  // these return update json
  wpi::util::json SetFlags(unsigned int flags);
  wpi::util::json SetPersistent(bool value);
  wpi::util::json SetRetained(bool value);
  wpi::util::json SetCached(bool value);
  wpi::util::json SetProperty(std::string_view name,
                              const wpi::util::json& value);
  wpi::util::json DeleteProperty(std::string_view name);

  // returns false if not object
  bool SetProperties(const wpi::util::json& update);

  void RefreshProperties(bool updateFlags);

  // returns update json
  wpi::util::json CompareProperties(const wpi::util::json& props);

  TopicInfo GetTopicInfo() const {
    TopicInfo info;
    info.topic = handle;
    info.name = name;
    info.type = type;
    info.type_str = typeStr;
    info.properties = m_propertiesStr;
    return info;
  }

  void ResetIfDoesNotExist();

  // invariants
  wpi::util::SignalObject<NT_Topic> handle;
  std::string name;
  bool special;

  Value lastValue;         // also stores timestamp
  Value lastValueNetwork;  // duplicate filter for accepted network values
  NT_Type type{NT_UNASSIGNED};
  std::string typeStr;
  wpi::util::json properties = wpi::util::json::object();
  LocalEntry* entry{nullptr};  // cached entry for GetEntry()

  bool onNetwork{false};  // true if there are any remote publishers
  ValueSource lastValueSource{ValueSource::LOCAL};

  wpi::util::SmallVector<LocalDataLoggerEntry, 1> datalogs;
  NT_Type datalogType{NT_UNASSIGNED};

  VectorSet<LocalPublisher*> localPublishers;
  VectorSet<LocalSubscriber*> localSubscribers;
  VectorSet<LocalMultiSubscriber*> multiSubscribers;
  VectorSet<LocalEntry*> entries;
  VectorSet<NT_Listener> listeners;

  void* userData{nullptr};

 private:
  // update flags from properties
  void RefreshFlags();

  unsigned int m_flags{0};            // for NT3 APIs
  std::string m_propertiesStr{"{}"};  // cached string for GetTopicInfo() et al
};

}  // namespace wpi::nt::local
