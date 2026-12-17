// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "WireEncoder.hpp"

#include <optional>
#include <string>

#include "Message.hpp"
#include "ProtocolVersions.hpp"
#include "PubSubOptions.hpp"
#include "wpi/nt/NetworkTableValue.hpp"
#include "wpi/util/json.hpp"
#include "wpi/util/mpack.h"
#include "wpi/util/raw_ostream.hpp"

using namespace wpi::nt;
using namespace wpi::nt::net;
using namespace mpack;

static int64_t ToWireTimestamp(int64_t time) {
  if (time == 0) {
    return 0;
  }
  int64_t wireTime = time / 1000;
  if (wireTime == 0) {
    return time > 0 ? 1 : -1;
  }
  return wireTime;
}

void wpi::nt::net::WireEncodePublish(wpi::util::raw_ostream& os, int pubuid,
                                     std::string_view name,
                                     std::string_view typeStr,
                                     const wpi::util::json& properties) {
  os << "{\"method\":\"" << PublishMsg::METHOD_STR << "\",\"params\":{";
  os << "\"name\":";
  wpi::util::json::stringify_string(os, name);
  os << ",\"properties\":";
  properties.marshal(os);
  os << ",\"pubuid\":";
  wpi::util::json::stringify_int(os, pubuid);
  os << ",\"type\":";
  wpi::util::json::stringify_string(os, typeStr);
  os << "}}";
}

void wpi::nt::net::WireEncodeUnpublish(wpi::util::raw_ostream& os, int pubuid) {
  os << "{\"method\":\"" << UnpublishMsg::METHOD_STR << "\",\"params\":{";
  os << "\"pubuid\":";
  wpi::util::json::stringify_int(os, pubuid);
  os << "}}";
}

void wpi::nt::net::WireEncodeSetProperties(wpi::util::raw_ostream& os,
                                           std::string_view name,
                                           const wpi::util::json& update) {
  os << "{\"method\":\"" << SetPropertiesMsg::METHOD_STR << "\",\"params\":{";
  os << "\"name\":";
  wpi::util::json::stringify_string(os, name);
  os << ",\"update\":";
  update.marshal(os);
  os << "}}";
}

template <typename T>
static void EncodePrefixes(wpi::util::raw_ostream& os,
                           std::span<const T> topicNames) {
  os << '[';
  bool first = true;
  for (auto&& name : topicNames) {
    if (first) {
      first = false;
    } else {
      os << ',';
    }
    wpi::util::json::stringify_string(os, name);
  }
  os << ']';
}

template <typename T>
static void WireEncodeSubscribeImpl(wpi::util::raw_ostream& os, int subuid,
                                    std::span<const T> topicNames,
                                    const PubSubOptionsImpl& options) {
  os << "{\"method\":\"" << SubscribeMsg::METHOD_STR << "\",\"params\":{";
  os << "\"options\":{";
  bool first = true;
  if (options.sendAll) {
    os << "\"all\":true";
    first = false;
  }
  if (options.topicsOnly) {
    if (!first) {
      os << ',';
    }
    os << "\"topicsonly\":true";
    first = false;
  }
  if (options.prefixMatch) {
    if (!first) {
      os << ',';
    }
    os << "\"prefix\":true";
    first = false;
  }
  if (options.refresh) {
    if (!first) {
      os << ',';
    }
    os << "\"refresh\":true";
    first = false;
  }
  if (options.periodicMs != PubSubOptionsImpl::DEFAULT_PERIODIC_MS) {
    if (!first) {
      os << ',';
    }
    os << "\"periodic\":";
    wpi::util::json::stringify_float(os, options.periodicMs / 1000.0);
  }
  os << "},\"topics\":";
  EncodePrefixes(os, topicNames);
  os << ",\"subuid\":";
  wpi::util::json::stringify_int(os, subuid);
  os << "}}";
}

void wpi::nt::net::WireEncodeSubscribe(
    wpi::util::raw_ostream& os, int subuid,
    std::span<const std::string_view> topicNames,
    const PubSubOptionsImpl& options) {
  WireEncodeSubscribeImpl(os, subuid, topicNames, options);
}

void wpi::nt::net::WireEncodeSubscribe(wpi::util::raw_ostream& os, int subuid,
                                       std::span<const std::string> topicNames,
                                       const PubSubOptionsImpl& options) {
  WireEncodeSubscribeImpl(os, subuid, topicNames, options);
}

void wpi::nt::net::WireEncodeUnsubscribe(wpi::util::raw_ostream& os,
                                         int subuid) {
  os << "{\"method\":\"" << UnsubscribeMsg::METHOD_STR << "\",\"params\":{";
  os << "\"subuid\":";
  wpi::util::json::stringify_int(os, subuid);
  os << "}}";
}

bool wpi::nt::net::WireEncodeText(wpi::util::raw_ostream& os,
                                  const ClientMessage& msg) {
  if (auto m = std::get_if<PublishMsg>(&msg.contents)) {
    WireEncodePublish(os, m->pubuid, m->name, m->typeStr, m->properties);
  } else if (auto m = std::get_if<UnpublishMsg>(&msg.contents)) {
    WireEncodeUnpublish(os, m->pubuid);
  } else if (auto m = std::get_if<SetPropertiesMsg>(&msg.contents)) {
    WireEncodeSetProperties(os, m->name, m->update);
  } else if (auto m = std::get_if<SubscribeMsg>(&msg.contents)) {
    WireEncodeSubscribe(os, m->subuid, m->topicNames, m->options);
  } else if (auto m = std::get_if<UnsubscribeMsg>(&msg.contents)) {
    WireEncodeUnsubscribe(os, m->subuid);
  } else {
    return false;
  }
  return true;
}

void wpi::nt::net::WireEncodeAnnounce(wpi::util::raw_ostream& os,
                                      std::string_view name, int id,
                                      std::string_view typeStr,
                                      const wpi::util::json& properties,
                                      std::optional<int> pubuid) {
  os << "{\"method\":\"" << AnnounceMsg::METHOD_STR << "\",\"params\":{";
  os << "\"id\":";
  wpi::util::json::stringify_int(os, id);
  os << ",\"name\":";
  wpi::util::json::stringify_string(os, name);
  os << ",\"properties\":";
  properties.marshal(os);
  if (pubuid) {
    os << ",\"pubuid\":";
    wpi::util::json::stringify_int(os, *pubuid);
  }
  os << ",\"type\":";
  wpi::util::json::stringify_string(os, typeStr);
  os << "}}";
}

void wpi::nt::net::WireEncodeUnannounce(wpi::util::raw_ostream& os,
                                        std::string_view name, int64_t id) {
  os << "{\"method\":\"" << UnannounceMsg::METHOD_STR << "\",\"params\":{";
  os << "\"id\":";
  wpi::util::json::stringify_int(os, id);
  os << ",\"name\":";
  wpi::util::json::stringify_string(os, name);
  os << "}}";
}

void wpi::nt::net::WireEncodePropertiesUpdate(wpi::util::raw_ostream& os,
                                              std::string_view name,
                                              const wpi::util::json& update,
                                              bool ack) {
  os << "{\"method\":\"" << PropertiesUpdateMsg::METHOD_STR
     << "\",\"params\":{";
  os << "\"name\":";
  wpi::util::json::stringify_string(os, name);
  os << ",\"update\":";
  update.marshal(os);
  if (ack) {
    os << ",\"ack\":true";
  }
  os << "}}";
}

bool wpi::nt::net::WireEncodeText(wpi::util::raw_ostream& os,
                                  const ServerMessage& msg) {
  if (auto m = std::get_if<AnnounceMsg>(&msg.contents)) {
    WireEncodeAnnounce(os, m->name, m->id, m->typeStr, m->properties,
                       m->pubuid);
  } else if (auto m = std::get_if<UnannounceMsg>(&msg.contents)) {
    WireEncodeUnannounce(os, m->name, m->id);
  } else if (auto m = std::get_if<PropertiesUpdateMsg>(&msg.contents)) {
    WireEncodePropertiesUpdate(os, m->name, m->update, m->ack);
  } else {
    return false;
  }
  return true;
}

bool wpi::nt::net::WireEncodeBinary(wpi::util::raw_ostream& os, int id,
                                    int64_t time, const Value& value,
                                    unsigned int protoRev) {
  char buf[128];
  mpack_writer_t writer;
  mpack_writer_init(&writer, buf, sizeof(buf));
  mpack_writer_set_context(&writer, &os);
  mpack_writer_set_flush(&writer, [](mpack_writer_t* writer, const char* buffer,
                                     size_t count) {
    static_cast<wpi::util::raw_ostream*>(writer->context)->write(buffer, count);
  });
  mpack_start_array(&writer, 4);
  mpack_write_int(&writer, id);
  mpack_write_int(&writer, protoRev >= NT_4_2 ? time : ToWireTimestamp(time));
  switch (value.type()) {
    case NT_BOOLEAN:
      mpack_write_u8(&writer, 0);
      mpack_write_bool(&writer, value.GetBoolean());
      break;
    case NT_INTEGER:
      mpack_write_u8(&writer, 2);
      mpack_write_int(&writer, value.GetInteger());
      break;
    case NT_FLOAT:
      mpack_write_u8(&writer, 3);
      mpack_write_float(&writer, value.GetFloat());
      break;
    case NT_DOUBLE:
      mpack_write_u8(&writer, 1);
      mpack_write_double(&writer, value.GetDouble());
      break;
    case NT_STRING: {
      auto v = value.GetString();
      mpack_write_u8(&writer, 4);
      mpack_write_str(&writer, v.data(), v.size());
      break;
    }
    case NT_RPC:
    case NT_RAW: {
      auto v = value.GetRaw();
      mpack_write_u8(&writer, 5);
      // MPack calls memcpy even for an empty binary value.
      auto data = reinterpret_cast<const char*>(v.data());
      mpack_write_bin(&writer, v.empty() ? "" : data, v.size());
      break;
    }
    case NT_BOOLEAN_ARRAY: {
      auto v = value.GetBooleanArray();
      mpack_write_u8(&writer, 16);
      mpack_start_array(&writer, v.size());
      for (auto val : v) {
        mpack_write_bool(&writer, val);
      }
      mpack_finish_array(&writer);
      break;
    }
    case NT_INTEGER_ARRAY: {
      auto v = value.GetIntegerArray();
      mpack_write_u8(&writer, 18);
      mpack_start_array(&writer, v.size());
      for (auto val : v) {
        mpack_write_int(&writer, val);
      }
      mpack_finish_array(&writer);
      break;
    }
    case NT_FLOAT_ARRAY: {
      auto v = value.GetFloatArray();
      mpack_write_u8(&writer, 19);
      mpack_start_array(&writer, v.size());
      for (auto val : v) {
        mpack_write_float(&writer, val);
      }
      mpack_finish_array(&writer);
      break;
    }
    case NT_DOUBLE_ARRAY: {
      auto v = value.GetDoubleArray();
      mpack_write_u8(&writer, 17);
      mpack_start_array(&writer, v.size());
      for (auto val : v) {
        mpack_write_double(&writer, val);
      }
      mpack_finish_array(&writer);
      break;
    }
    case NT_STRING_ARRAY: {
      auto v = value.GetStringArray();
      mpack_write_u8(&writer, 20);
      mpack_start_array(&writer, v.size());
      for (auto&& val : v) {
        mpack_write_str(&writer, val.data(), val.size());
      }
      mpack_finish_array(&writer);
      break;
    }
    default:
      return false;
  }
  mpack_finish_array(&writer);
  return mpack_writer_destroy(&writer) == mpack_ok;
}
