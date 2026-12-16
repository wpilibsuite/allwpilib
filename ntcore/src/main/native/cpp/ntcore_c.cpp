// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/nt/ntcore_c.h"

#include <stdint.h>

#include <cassert>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

#include "Value_internal.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/MemAlloc.hpp"
#include "wpi/util/SmallVector.hpp"
#include "wpi/util/json.hpp"
#include "wpi/util/string.hpp"

using namespace wpi::nt;

// Conversion helpers

static void ConvertToC(const TopicInfo& in, NT_TopicInfo* out) {
  out->topic = in.topic;
  ConvertToC(in.name, &out->name);
  out->type = in.type;
  ConvertToC(in.type_str, &out->type_str);
  ConvertToC(in.properties, &out->properties);
}

static void ConvertToC(const ConnectionInfo& in, NT_ConnectionInfo* out) {
  ConvertToC(in.remote_id, &out->remote_id);
  ConvertToC(in.remote_ip, &out->remote_ip);
  ConvertToC(in.local_ip, &out->local_ip);
  out->remote_port = in.remote_port;
  out->local_port = in.local_port;
  out->last_update = in.last_update;
  out->protocol_version = in.protocol_version;
}

static void ConvertToC(const ValueEventData& in, NT_ValueEventData* out) {
  out->topic = in.topic;
  out->subentry = in.subentry;
  ConvertToC(in.value, &out->value);
}

static void ConvertToC(const LogMessage& in, NT_LogMessage* out) {
  out->level = in.level;
  ConvertToC(in.filename, &out->filename);
  out->line = in.line;
  ConvertToC(in.message, &out->message);
}

static void ConvertToC(const TimeSyncEventData& in, NT_TimeSyncEventData* out) {
  out->serverTimeOffset = in.serverTimeOffset;
  out->rtt2 = in.rtt2;
  out->valid = in.valid;
  out->state = static_cast<NT_TimeSyncState>(in.state);
  out->sampleAge = in.sampleAge;
  out->driftPpm = in.driftPpm;
  out->uncertainty = in.uncertainty;
}

static void ConvertToC(const Event& in, NT_Event* out) {
  out->listener = in.listener;
  out->flags = in.flags;
  if ((in.flags & NT_EVENT_VALUE_ALL) != 0) {
    if (auto v = in.GetValueEventData()) {
      return ConvertToC(*v, &out->data.valueData);
    }
  } else if ((in.flags & NT_EVENT_TOPIC) != 0) {
    if (auto v = in.GetTopicInfo()) {
      return ConvertToC(*v, &out->data.topicInfo);
    }
  } else if ((in.flags & NT_EVENT_CONNECTION) != 0) {
    if (auto v = in.GetConnectionInfo()) {
      return ConvertToC(*v, &out->data.connInfo);
    }
  } else if ((in.flags & NT_EVENT_LOG_MESSAGE) != 0) {
    if (auto v = in.GetLogMessage()) {
      return ConvertToC(*v, &out->data.logMessage);
    }
  } else if ((in.flags & NT_EVENT_TIME_SYNC) != 0) {
    if (auto v = in.GetTimeSyncEventData()) {
      return ConvertToC(*v, &out->data.timeSyncData);
    }
  }
  out->flags = NT_EVENT_NONE;  // sanity to make sure we don't dispose
}

static void DisposeConnectionInfo(NT_ConnectionInfo* info) {
  WPI_FreeString(&info->remote_id);
  WPI_FreeString(&info->remote_ip);
  WPI_FreeString(&info->local_ip);
}

static void DisposeTopicInfo(NT_TopicInfo* info) {
  WPI_FreeString(&info->name);
  WPI_FreeString(&info->type_str);
  WPI_FreeString(&info->properties);
}

static void DisposeLogMessage(NT_LogMessage* msg) {
  WPI_FreeString(&msg->filename);
  WPI_FreeString(&msg->message);
}

static void DisposeEvent(NT_Event* event) {
  if ((event->flags & NT_EVENT_VALUE_ALL) != 0) {
    NT_DisposeValue(&event->data.valueData.value);
  } else if ((event->flags & NT_EVENT_TOPIC) != 0) {
    DisposeTopicInfo(&event->data.topicInfo);
  } else if ((event->flags & NT_EVENT_CONNECTION) != 0) {
    DisposeConnectionInfo(&event->data.connInfo);
  } else if ((event->flags & NT_EVENT_LOG_MESSAGE) != 0) {
    DisposeLogMessage(&event->data.logMessage);
  }
}

static PubSubOptions ConvertToCpp(const NT_PubSubOptions* in) {
  PubSubOptions out;
  if (!in) {
    return out;
  }
  out.pollStorage = in->pollStorage;
  out.periodic = in->periodic;
  out.excludePublisher = in->excludePublisher;
  out.sendAll = in->sendAll;
  out.topicsOnly = in->topicsOnly;
  out.prefixMatch = in->prefixMatch;
  out.keepDuplicates = in->keepDuplicates;
  out.disableRemote = in->disableRemote;
  out.disableLocal = in->disableLocal;
  out.excludeSelf = in->excludeSelf;
  out.hidden = in->hidden;
  if (in->structSize >=
      offsetof(NT_PubSubOptions, disableSignal) + sizeof(in->disableSignal)) {
    out.disableSignal = in->disableSignal;
  }
  return out;
}

extern "C" {

/*
 * Instance Functions
 */

NT_Inst NT_GetDefaultInstance(void) {
  return wpi::nt::GetDefaultInstance();
}

NT_Inst NT_CreateInstance(void) {
  return wpi::nt::CreateInstance();
}

void NT_DestroyInstance(NT_Inst inst) {
  return wpi::nt::DestroyInstance(inst);
}

NT_Inst NT_GetInstanceFromHandle(NT_Handle handle) {
  return wpi::nt::GetInstanceFromHandle(handle);
}

/*
 * Table Functions
 */

NT_Entry NT_GetEntry(NT_Inst inst, const struct WPI_String* name) {
  return wpi::nt::GetEntry(inst, wpi::util::to_string_view(name));
}

void NT_GetEntryName(NT_Entry entry, struct WPI_String* name) {
  wpi::nt::ConvertToC(wpi::nt::GetEntryName(entry), name);
}

enum NT_Type NT_GetEntryType(NT_Entry entry) {
  return wpi::nt::GetEntryType(entry);
}

int64_t NT_GetEntryLastChange(NT_Entry entry) {
  return wpi::nt::GetEntryLastChange(entry);
}

void NT_GetEntryValue(NT_Entry entry, struct NT_Value* value) {
  NT_GetEntryValueType(entry, 0, value);
}

void NT_GetEntryValueType(NT_Entry entry, unsigned int types,
                          struct NT_Value* value) {
  NT_InitValue(value);
  auto v = wpi::nt::GetEntryValue(entry);
  if (!v) {
    return;
  }
  if (types != 0 && (types & v.type()) == 0) {
    return;
  }
  ConvertToC(v, value);
}

int NT_SetDefaultEntryValue(NT_Entry entry,
                            const struct NT_Value* default_value) {
  return wpi::nt::SetDefaultEntryValue(entry, ConvertFromC(*default_value));
}

int NT_SetEntryValue(NT_Entry entry, const struct NT_Value* value) {
  return wpi::nt::SetEntryValue(entry, ConvertFromC(*value));
}

void NT_SetEntryFlags(NT_Entry entry, unsigned int flags) {
  wpi::nt::SetEntryFlags(entry, flags);
}

unsigned int NT_GetEntryFlags(NT_Entry entry) {
  return wpi::nt::GetEntryFlags(entry);
}

struct NT_Value* NT_ReadQueueValue(NT_Handle subentry, size_t* count) {
  return ConvertToC<NT_Value>(wpi::nt::ReadQueueValue(subentry), count);
}

struct NT_Value* NT_ReadQueueValueType(NT_Handle subentry, unsigned int types,
                                       size_t* count) {
  return ConvertToC<NT_Value>(wpi::nt::ReadQueueValue(subentry, types), count);
}

NT_Topic* NT_GetTopics(NT_Inst inst, const struct WPI_String* prefix,
                       unsigned int types, size_t* count) {
  auto info_v =
      wpi::nt::GetTopics(inst, wpi::util::to_string_view(prefix), types);
  return ConvertToC<NT_Topic>(info_v, count);
}

NT_Topic* NT_GetTopicsStr(NT_Inst inst, const struct WPI_String* prefix,
                          const struct WPI_String* types, size_t types_len,
                          size_t* count) {
  wpi::util::SmallVector<std::string_view, 4> typesCpp;
  typesCpp.reserve(types_len);
  for (size_t i = 0; i < types_len; ++i) {
    typesCpp.emplace_back(wpi::util::to_string_view(&types[i]));
  }
  auto info_v =
      wpi::nt::GetTopics(inst, wpi::util::to_string_view(prefix), typesCpp);
  return ConvertToC<NT_Topic>(info_v, count);
}

struct NT_TopicInfo* NT_GetTopicInfos(NT_Inst inst,
                                      const struct WPI_String* prefix,
                                      unsigned int types, size_t* count) {
  auto info_v =
      wpi::nt::GetTopicInfo(inst, wpi::util::to_string_view(prefix), types);
  return ConvertToC<NT_TopicInfo>(info_v, count);
}

struct NT_TopicInfo* NT_GetTopicInfosStr(NT_Inst inst,
                                         const struct WPI_String* prefix,
                                         const struct WPI_String* types,
                                         size_t types_len, size_t* count) {
  wpi::util::SmallVector<std::string_view, 4> typesCpp;
  typesCpp.reserve(types_len);
  for (size_t i = 0; i < types_len; ++i) {
    typesCpp.emplace_back(wpi::util::to_string_view(&types[i]));
  }
  auto info_v =
      wpi::nt::GetTopicInfo(inst, wpi::util::to_string_view(prefix), typesCpp);
  return ConvertToC<NT_TopicInfo>(info_v, count);
}

NT_Bool NT_GetTopicInfo(NT_Topic topic, struct NT_TopicInfo* info) {
  auto info_v = wpi::nt::GetTopicInfo(topic);
  if (info_v.name.empty()) {
    return false;
  }
  ConvertToC(info_v, info);
  return true;
}

NT_Topic NT_GetTopic(NT_Inst inst, const struct WPI_String* name) {
  return wpi::nt::GetTopic(inst, wpi::util::to_string_view(name));
}

void NT_GetTopicName(NT_Topic topic, struct WPI_String* name) {
  wpi::nt::ConvertToC(wpi::nt::GetTopicName(topic), name);
}

void* NT_GetTopicUserData(NT_Topic topic) {
  return wpi::nt::GetTopicUserData(topic);
}

void NT_SetTopicUserData(NT_Topic topic, void* userData) {
  wpi::nt::SetTopicUserData(topic, userData);
}

NT_Type NT_GetTopicType(NT_Topic topic) {
  return wpi::nt::GetTopicType(topic);
}

void NT_GetTopicTypeString(NT_Topic topic, struct WPI_String* type) {
  wpi::nt::ConvertToC(wpi::nt::GetTopicTypeString(topic), type);
}

void NT_SetTopicPersistent(NT_Topic topic, NT_Bool value) {
  wpi::nt::SetTopicPersistent(topic, value);
}

NT_Bool NT_GetTopicPersistent(NT_Topic topic) {
  return wpi::nt::GetTopicPersistent(topic);
}

void NT_SetTopicRetained(NT_Topic topic, NT_Bool value) {
  wpi::nt::SetTopicRetained(topic, value);
}

NT_Bool NT_GetTopicRetained(NT_Topic topic) {
  return wpi::nt::GetTopicRetained(topic);
}

void NT_SetTopicCached(NT_Topic topic, NT_Bool value) {
  wpi::nt::SetTopicCached(topic, value);
}

NT_Bool NT_GetTopicCached(NT_Topic topic) {
  return wpi::nt::GetTopicCached(topic);
}

NT_Bool NT_GetTopicExists(NT_Handle handle) {
  return wpi::nt::GetTopicExists(handle);
}

void NT_GetTopicProperty(NT_Topic topic, const struct WPI_String* name,
                         struct WPI_String* prop) {
  wpi::util::json j =
      wpi::nt::GetTopicProperty(topic, wpi::util::to_string_view(name));
  wpi::nt::ConvertToC(j.to_string(), prop);
}

NT_Bool NT_SetTopicProperty(NT_Topic topic, const struct WPI_String* name,
                            const struct WPI_String* value) {
  auto j = wpi::util::json::parse(wpi::util::to_string_view(value));
  if (!j) {
    return false;
  }
  wpi::nt::SetTopicProperty(topic, wpi::util::to_string_view(name), *j);
  return true;
}

void NT_DeleteTopicProperty(NT_Topic topic, const struct WPI_String* name) {
  wpi::nt::DeleteTopicProperty(topic, wpi::util::to_string_view(name));
}

void NT_GetTopicProperties(NT_Topic topic, struct WPI_String* property) {
  wpi::util::json j = wpi::nt::GetTopicProperties(topic);
  wpi::nt::ConvertToC(j.to_string(), property);
}

NT_Bool NT_SetTopicProperties(NT_Topic topic,
                              const struct WPI_String* properties) {
  auto j = wpi::util::json::parse(wpi::util::to_string_view(properties));
  if (!j) {
    return false;
  }
  return wpi::nt::SetTopicProperties(topic, *j);
}

NT_Subscriber NT_Subscribe(NT_Topic topic, NT_Type type,
                           const struct WPI_String* typeStr,
                           const struct NT_PubSubOptions* options) {
  return wpi::nt::Subscribe(topic, type, wpi::util::to_string_view(typeStr),
                            ConvertToCpp(options));
}

void NT_Unsubscribe(NT_Subscriber sub) {
  return wpi::nt::Unsubscribe(sub);
}

NT_Publisher NT_Publish(NT_Topic topic, NT_Type type,
                        const struct WPI_String* typeStr,
                        const struct NT_PubSubOptions* options) {
  return wpi::nt::Publish(topic, type, wpi::util::to_string_view(typeStr),
                          ConvertToCpp(options));
}

NT_Publisher NT_PublishEx(NT_Topic topic, NT_Type type,
                          const struct WPI_String* typeStr,
                          const struct WPI_String* properties,
                          const struct NT_PubSubOptions* options) {
  wpi::util::json j;
  if (properties->len == 0) {
    // gracefully handle empty string
    j = wpi::util::json::object();
  } else {
    auto ex = wpi::util::json::parse(wpi::util::to_string_view(properties));
    if (!ex) {
      return {};
    }
    j = std::move(*ex);
  }

  return wpi::nt::PublishEx(topic, type, wpi::util::to_string_view(typeStr), j,
                            ConvertToCpp(options));
}

void NT_Unpublish(NT_Handle pubentry) {
  return wpi::nt::Unpublish(pubentry);
}

NT_Entry NT_GetEntryEx(NT_Topic topic, NT_Type type,
                       const struct WPI_String* typeStr,
                       const struct NT_PubSubOptions* options) {
  return wpi::nt::GetEntry(topic, type, wpi::util::to_string_view(typeStr),
                           ConvertToCpp(options));
}

void NT_ReleaseEntry(NT_Entry entry) {
  wpi::nt::ReleaseEntry(entry);
}

void NT_Release(NT_Handle pubsubentry) {
  wpi::nt::Release(pubsubentry);
}

NT_Topic NT_GetTopicFromHandle(NT_Handle pubsubentry) {
  return wpi::nt::GetTopicFromHandle(pubsubentry);
}

NT_MultiSubscriber NT_SubscribeMultiple(
    NT_Inst inst, const struct WPI_String* prefixes, size_t prefixes_len,
    const struct NT_PubSubOptions* options) {
  wpi::util::SmallVector<std::string_view, 8> p;
  p.resize_for_overwrite(prefixes_len);
  for (size_t i = 0; i < prefixes_len; ++i) {
    p[i] = wpi::util::to_string_view(&prefixes[i]);
  }
  return wpi::nt::SubscribeMultiple(inst, p, ConvertToCpp(options));
}

void NT_UnsubscribeMultiple(NT_MultiSubscriber sub) {
  wpi::nt::UnsubscribeMultiple(sub);
}

/*
 * Callback Creation Functions
 */

NT_ListenerPoller NT_CreateListenerPoller(NT_Inst inst) {
  return wpi::nt::CreateListenerPoller(inst);
}

void NT_DestroyListenerPoller(NT_ListenerPoller poller) {
  wpi::nt::DestroyListenerPoller(poller);
}

struct NT_Event* NT_ReadListenerQueue(NT_ListenerPoller poller, size_t* len) {
  auto arr_cpp = wpi::nt::ReadListenerQueue(poller);
  return ConvertToC<NT_Event>(arr_cpp, len);
}

void NT_RemoveListener(NT_Listener listener) {
  wpi::nt::RemoveListener(listener);
}

NT_Bool NT_WaitForListenerQueue(NT_Handle handle, double timeout) {
  return wpi::nt::WaitForListenerQueue(handle, timeout);
}

NT_Listener NT_AddListenerSingle(NT_Inst inst, const struct WPI_String* prefix,
                                 unsigned int mask, void* data,
                                 NT_ListenerCallback callback) {
  std::string_view p = wpi::util::to_string_view(prefix);
  return wpi::nt::AddListener(inst, {{p}}, mask, [=](auto& event) {
    NT_Event event_c;
    ConvertToC(event, &event_c);
    callback(data, &event_c);
    DisposeEvent(&event_c);
  });
}

NT_Listener NT_AddListenerMultiple(NT_Inst inst,
                                   const struct WPI_String* prefixes,
                                   size_t prefixes_len, unsigned int mask,
                                   void* data, NT_ListenerCallback callback) {
  wpi::util::SmallVector<std::string_view, 8> p;
  p.reserve(prefixes_len);
  for (size_t i = 0; i < prefixes_len; ++i) {
    p.emplace_back(prefixes[i].str, prefixes[i].len);
  }
  return wpi::nt::AddListener(inst, p, mask, [=](auto& event) {
    NT_Event event_c;
    ConvertToC(event, &event_c);
    callback(data, &event_c);
    DisposeEvent(&event_c);
  });
}

NT_Listener NT_AddListener(NT_Topic topic, unsigned int mask, void* data,
                           NT_ListenerCallback callback) {
  return wpi::nt::AddListener(topic, mask, [=](auto& event) {
    NT_Event event_c;
    ConvertToC(event, &event_c);
    callback(data, &event_c);
    DisposeEvent(&event_c);
  });
}

NT_Listener NT_AddPolledListenerSingle(NT_ListenerPoller poller,
                                       const struct WPI_String* prefix,
                                       unsigned int mask) {
  std::string_view p = wpi::util::to_string_view(prefix);
  return wpi::nt::AddPolledListener(poller, {{p}}, mask);
}

NT_Listener NT_AddPolledListenerMultiple(NT_ListenerPoller poller,
                                         const struct WPI_String* prefixes,
                                         size_t prefixes_len,
                                         unsigned int mask) {
  wpi::util::SmallVector<std::string_view, 8> p;
  p.reserve(prefixes_len);
  for (size_t i = 0; i < prefixes_len; ++i) {
    p.emplace_back(prefixes[i].str, prefixes[i].len);
  }
  return wpi::nt::AddPolledListener(poller, p, mask);
}

NT_Listener NT_AddPolledListener(NT_ListenerPoller poller, NT_Topic topic,
                                 unsigned int mask) {
  return wpi::nt::AddPolledListener(poller, topic, mask);
}

/*
 * Client/Server Functions
 */

unsigned int NT_GetNetworkMode(NT_Inst inst) {
  return wpi::nt::GetNetworkMode(inst);
}

void NT_StartLocal(NT_Inst inst) {
  wpi::nt::StartLocal(inst);
}

void NT_StopLocal(NT_Inst inst) {
  wpi::nt::StopLocal(inst);
}

void NT_StartServer(NT_Inst inst, const struct NT_ServerOptions* options) {
  wpi::nt::ServerOptions opts;
  if (options) {
    if (options->persistFilename) {
      opts.persistFilename =
          wpi::util::to_string_view(options->persistFilename);
    }
    opts.listenAddress = wpi::util::to_string_view(options->listenAddress);
    opts.mdnsService = wpi::util::to_string_view(options->mdnsService);
    opts.port = options->port;
    opts.disableUdpTimeSync = options->disableUdpTimeSync;
  }
  wpi::nt::StartServer(inst, opts);
}

void NT_StopServer(NT_Inst inst) {
  wpi::nt::StopServer(inst);
}

void NT_StartClient(NT_Inst inst, const struct WPI_String* identity,
                    const struct NT_ClientOptions* options) {
  wpi::nt::ClientOptions opts;
  if (options) {
    opts.timeSyncMode =
        static_cast<wpi::nt::TimeSyncMode>(options->timeSyncMode);
    if (options->structSize >= offsetof(NT_ClientOptions, timeSyncOnly) +
                                   sizeof(options->timeSyncOnly)) {
      opts.timeSyncOnly = options->timeSyncOnly;
    }
  }
  wpi::nt::StartClient(inst, wpi::util::to_string_view(identity), opts);
}

void NT_StopClient(NT_Inst inst) {
  wpi::nt::StopClient(inst);
}

void NT_SetServer(NT_Inst inst, const struct WPI_String* server_name,
                  unsigned int port) {
  wpi::nt::SetServer(inst, wpi::util::to_string_view(server_name), port);
}

void NT_SetServerMulti(NT_Inst inst, size_t count,
                       const struct WPI_String* server_names,
                       const unsigned int* ports) {
  std::vector<std::pair<std::string_view, unsigned int>> servers;
  servers.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    servers.emplace_back(
        std::pair{wpi::util::to_string_view(&server_names[i]), ports[i]});
  }
  wpi::nt::SetServer(inst, servers);
}

void NT_SetServerTeam(NT_Inst inst, const struct WPI_String* team,
                      unsigned int port) {
  wpi::nt::SetServerTeam(inst, wpi::util::to_string_view(team), port);
}

void NT_SetServerFixed(NT_Inst inst, const struct WPI_String* team,
                       unsigned int port) {
  wpi::nt::SetServerFixed(inst, wpi::util::to_string_view(team), port);
}

void NT_SetServerMdns(NT_Inst inst, const struct WPI_String* service_name) {
  wpi::nt::SetServerMdns(inst, wpi::util::to_string_view(service_name));
}

void NT_SetServerMdnsMulti(NT_Inst inst, const struct WPI_String* service_name,
                           size_t count, const struct WPI_String* server_names,
                           const unsigned int* ports) {
  NT_SetServerMdnsMultiPort(inst, service_name, 0, count, server_names, ports);
}

void NT_SetServerMdnsMultiPort(NT_Inst inst,
                               const struct WPI_String* service_name,
                               unsigned int mdns_port, size_t count,
                               const struct WPI_String* server_names,
                               const unsigned int* ports) {
  std::vector<std::pair<std::string_view, unsigned int>> servers;
  servers.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    servers.emplace_back(
        std::pair{wpi::util::to_string_view(&server_names[i]), ports[i]});
  }
  wpi::nt::SetServerMdns(inst, wpi::util::to_string_view(service_name),
                         mdns_port, servers);
}

void NT_Disconnect(NT_Inst inst) {
  wpi::nt::Disconnect(inst);
}

void NT_StartDSClient(NT_Inst inst, unsigned int port) {
  wpi::nt::StartDSClient(inst, port);
}

void NT_StopDSClient(NT_Inst inst) {
  wpi::nt::StopDSClient(inst);
}

void NT_FlushLocal(NT_Inst inst) {
  wpi::nt::FlushLocal(inst);
}

void NT_Flush(NT_Inst inst) {
  wpi::nt::Flush(inst);
}

NT_Bool NT_IsConnected(NT_Inst inst) {
  return wpi::nt::IsConnected(inst);
}

struct NT_ConnectionInfo* NT_GetConnections(NT_Inst inst, size_t* count) {
  auto conn_v = wpi::nt::GetConnections(inst);
  return ConvertToC<NT_ConnectionInfo>(conn_v, count);
}

void NT_GetTimeSyncStatus(NT_Inst inst, NT_TimeSyncEventData* status) {
  ConvertToC(wpi::nt::GetTimeSyncStatus(inst), status);
}

int64_t NT_GetServerTimeOffset(NT_Inst inst, NT_Bool* valid) {
  if (auto v = wpi::nt::GetServerTimeOffset(inst)) {
    *valid = true;
    return *v;
  } else {
    *valid = false;
    return 0;
  }
}

/*
 * Utility Functions
 */

int64_t NT_Now(void) {
  return wpi::nt::Now();
}

void NT_SetNow(int64_t timestamp) {
  wpi::nt::SetNow(timestamp);
}

NT_DataLogger NT_StartEntryDataLog(NT_Inst inst, struct WPI_DataLog* log,
                                   const struct WPI_String* prefix,
                                   const struct WPI_String* logPrefix) {
  return wpi::nt::StartEntryDataLog(
      inst, *reinterpret_cast<wpi::log::DataLog*>(log),
      wpi::util::to_string_view(prefix), wpi::util::to_string_view(logPrefix));
}

void NT_StopEntryDataLog(NT_DataLogger logger) {
  wpi::nt::StopEntryDataLog(logger);
}

NT_ConnectionDataLogger NT_StartConnectionDataLog(
    NT_Inst inst, struct WPI_DataLog* log, const struct WPI_String* name) {
  return wpi::nt::StartConnectionDataLog(
      inst, *reinterpret_cast<wpi::log::DataLog*>(log),
      wpi::util::to_string_view(name));
}

void NT_StopConnectionDataLog(NT_ConnectionDataLogger logger) {
  wpi::nt::StopConnectionDataLog(logger);
}

NT_Listener NT_AddLogger(NT_Inst inst, unsigned int min_level,
                         unsigned int max_level, void* data,
                         NT_ListenerCallback func) {
  return wpi::nt::AddLogger(inst, min_level, max_level, [=](auto& event) {
    NT_Event event_c;
    ConvertToC(event, &event_c);
    func(data, &event_c);
    NT_DisposeEvent(&event_c);
  });
}

NT_Listener NT_AddPolledLogger(NT_ListenerPoller poller, unsigned int min_level,
                               unsigned int max_level) {
  return wpi::nt::AddPolledLogger(poller, min_level, max_level);
}

NT_Bool NT_HasSchema(NT_Inst inst, const struct WPI_String* name) {
  return wpi::nt::HasSchema(inst, wpi::util::to_string_view(name));
}

void NT_AddSchema(NT_Inst inst, const struct WPI_String* name,
                  const struct WPI_String* type, const uint8_t* schema,
                  size_t schemaSize) {
  wpi::nt::AddSchema(inst, wpi::util::to_string_view(name),
                     wpi::util::to_string_view(type), {schema, schemaSize});
}

void NT_DisposeValue(NT_Value* value) {
  switch (value->type) {
    case NT_UNASSIGNED:
    case NT_BOOLEAN:
    case NT_INTEGER:
    case NT_FLOAT:
    case NT_DOUBLE:
      break;
    case NT_STRING:
      WPI_FreeString(&value->data.v_string);
      break;
    case NT_RAW:
      std::free(value->data.v_raw.data);
      break;
    case NT_BOOLEAN_ARRAY:
      std::free(value->data.arr_boolean.arr);
      break;
    case NT_INTEGER_ARRAY:
      std::free(value->data.arr_int.arr);
      break;
    case NT_FLOAT_ARRAY:
      std::free(value->data.arr_float.arr);
      break;
    case NT_DOUBLE_ARRAY:
      std::free(value->data.arr_double.arr);
      break;
    case NT_STRING_ARRAY: {
      for (size_t i = 0; i < value->data.arr_string.size; i++) {
        WPI_FreeString(&value->data.arr_string.arr[i]);
      }
      std::free(value->data.arr_string.arr);
      break;
    }
    default:
      assert(false && "unknown value type");
  }
  value->type = NT_UNASSIGNED;
  value->last_change = 0;
  value->server_time = 0;
}

void NT_InitValue(NT_Value* value) {
  value->type = NT_UNASSIGNED;
  value->last_change = 0;
  value->server_time = 0;
}

void NT_DisposeValueArray(struct NT_Value* arr, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    NT_DisposeValue(&arr[i]);
  }
  std::free(arr);
}

void NT_DisposeConnectionInfoArray(NT_ConnectionInfo* arr, size_t count) {
  for (size_t i = 0; i < count; i++) {
    DisposeConnectionInfo(&arr[i]);
  }
  std::free(arr);
}

void NT_DisposeTopicInfoArray(NT_TopicInfo* arr, size_t count) {
  for (size_t i = 0; i < count; i++) {
    DisposeTopicInfo(&arr[i]);
  }
  std::free(arr);
}

void NT_DisposeTopicInfo(NT_TopicInfo* info) {
  DisposeTopicInfo(info);
}

void NT_DisposeEventArray(NT_Event* arr, size_t count) {
  for (size_t i = 0; i < count; i++) {
    DisposeEvent(&arr[i]);
  }
  std::free(arr);
}

void NT_DisposeEvent(NT_Event* event) {
  DisposeEvent(event);
}

/* Interop Utility Functions */

/* Array and Struct Allocations */

char* NT_AllocateCharArray(size_t size) {
  char* retVal =
      static_cast<char*>(wpi::util::safe_malloc(size * sizeof(char)));
  return retVal;
}

int* NT_AllocateBooleanArray(size_t size) {
  int* retVal = static_cast<int*>(wpi::util::safe_malloc(size * sizeof(int)));
  return retVal;
}

int64_t* NT_AllocateIntegerArray(size_t size) {
  int64_t* retVal =
      static_cast<int64_t*>(wpi::util::safe_malloc(size * sizeof(int64_t)));
  return retVal;
}

float* NT_AllocateFloatArray(size_t size) {
  float* retVal =
      static_cast<float*>(wpi::util::safe_malloc(size * sizeof(float)));
  return retVal;
}

double* NT_AllocateDoubleArray(size_t size) {
  double* retVal =
      static_cast<double*>(wpi::util::safe_malloc(size * sizeof(double)));
  return retVal;
}

void NT_FreeCharArray(char* v_char) {
  std::free(v_char);
}
void NT_FreeBooleanArray(int* v_boolean) {
  std::free(v_boolean);
}
void NT_FreeIntegerArray(int64_t* v_int) {
  std::free(v_int);
}
void NT_FreeFloatArray(float* v_float) {
  std::free(v_float);
}
void NT_FreeDoubleArray(double* v_double) {
  std::free(v_double);
}

enum NT_Type NT_GetValueType(const struct NT_Value* value) {
  if (!value) {
    return NT_Type::NT_UNASSIGNED;
  }
  return value->type;
}

NT_Bool NT_GetValueBoolean(const struct NT_Value* value, int64_t* last_change,
                           NT_Bool* v_boolean) {
  if (!value || value->type != NT_Type::NT_BOOLEAN) {
    return 0;
  }
  *v_boolean = value->data.v_boolean;
  *last_change = value->last_change;
  return 1;
}

NT_Bool NT_GetValueInteger(const struct NT_Value* value, int64_t* last_change,
                           int64_t* v_int) {
  if (!value || value->type != NT_Type::NT_INTEGER) {
    return 0;
  }
  *last_change = value->last_change;
  *v_int = value->data.v_int;
  return 1;
}

NT_Bool NT_GetValueFloat(const struct NT_Value* value, int64_t* last_change,
                         float* v_float) {
  if (!value || value->type != NT_Type::NT_FLOAT) {
    return 0;
  }
  *last_change = value->last_change;
  *v_float = value->data.v_float;
  return 1;
}

NT_Bool NT_GetValueDouble(const struct NT_Value* value, int64_t* last_change,
                          double* v_double) {
  if (!value || value->type != NT_Type::NT_DOUBLE) {
    return 0;
  }
  *last_change = value->last_change;
  *v_double = value->data.v_double;
  return 1;
}

char* NT_GetValueString(const struct NT_Value* value, int64_t* last_change,
                        size_t* str_len) {
  if (!value || value->type != NT_Type::NT_STRING) {
    return nullptr;
  }
  *last_change = value->last_change;
  *str_len = value->data.v_string.len;
  char* str =
      static_cast<char*>(wpi::util::safe_malloc(value->data.v_string.len + 1));
  std::memcpy(str, value->data.v_string.str, value->data.v_string.len + 1);
  return str;
}

uint8_t* NT_GetValueRaw(const struct NT_Value* value, int64_t* last_change,
                        size_t* raw_len) {
  if (!value || value->type != NT_Type::NT_RAW) {
    return nullptr;
  }
  *last_change = value->last_change;
  *raw_len = value->data.v_raw.size;
  uint8_t* raw =
      static_cast<uint8_t*>(wpi::util::safe_malloc(value->data.v_raw.size));
  std::memcpy(raw, value->data.v_raw.data, value->data.v_raw.size);
  return raw;
}

NT_Bool* NT_GetValueBooleanArray(const struct NT_Value* value,
                                 int64_t* last_change, size_t* arr_size) {
  if (!value || value->type != NT_Type::NT_BOOLEAN_ARRAY) {
    return nullptr;
  }
  *last_change = value->last_change;
  *arr_size = value->data.arr_boolean.size;
  NT_Bool* arr = static_cast<int*>(
      wpi::util::safe_malloc(value->data.arr_boolean.size * sizeof(NT_Bool)));
  std::memcpy(arr, value->data.arr_boolean.arr,
              value->data.arr_boolean.size * sizeof(NT_Bool));
  return arr;
}

int64_t* NT_GetValueIntegerArray(const struct NT_Value* value,
                                 int64_t* last_change, size_t* arr_size) {
  if (!value || value->type != NT_Type::NT_INTEGER_ARRAY) {
    return nullptr;
  }
  *last_change = value->last_change;
  *arr_size = value->data.arr_int.size;
  int64_t* arr = static_cast<int64_t*>(
      wpi::util::safe_malloc(value->data.arr_int.size * sizeof(int64_t)));
  std::memcpy(arr, value->data.arr_int.arr,
              value->data.arr_int.size * sizeof(int64_t));
  return arr;
}

float* NT_GetValueFloatArray(const struct NT_Value* value, int64_t* last_change,
                             size_t* arr_size) {
  if (!value || value->type != NT_Type::NT_FLOAT_ARRAY) {
    return nullptr;
  }
  *last_change = value->last_change;
  *arr_size = value->data.arr_float.size;
  float* arr = static_cast<float*>(
      wpi::util::safe_malloc(value->data.arr_float.size * sizeof(float)));
  std::memcpy(arr, value->data.arr_float.arr,
              value->data.arr_float.size * sizeof(float));
  return arr;
}

double* NT_GetValueDoubleArray(const struct NT_Value* value,
                               int64_t* last_change, size_t* arr_size) {
  if (!value || value->type != NT_Type::NT_DOUBLE_ARRAY) {
    return nullptr;
  }
  *last_change = value->last_change;
  *arr_size = value->data.arr_double.size;
  double* arr = static_cast<double*>(
      wpi::util::safe_malloc(value->data.arr_double.size * sizeof(double)));
  std::memcpy(arr, value->data.arr_double.arr,
              value->data.arr_double.size * sizeof(double));
  return arr;
}

struct WPI_String* NT_GetValueStringArray(const struct NT_Value* value,
                                          int64_t* last_change,
                                          size_t* arr_size) {
  if (!value || value->type != NT_Type::NT_STRING_ARRAY) {
    return nullptr;
  }
  *last_change = value->last_change;
  *arr_size = value->data.arr_string.size;
  struct WPI_String* arr = WPI_AllocateStringArray(value->data.arr_string.size);
  for (size_t i = 0; i < value->data.arr_string.size; ++i) {
    size_t len = value->data.arr_string.arr[i].len;
    auto write = WPI_AllocateString(&arr[i], len);
    std::memcpy(write, value->data.arr_string.arr[i].str, len);
  }
  return arr;
}

}  // extern "C"
