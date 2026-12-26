// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/MessagePack.hpp"
#include "wpi/util/mpack.h"

using namespace mpack;

using namespace wpi::nt::meta;

// MPack's discard recursively walks containers without a depth limit.
// Only use it for leaf values. Each iteration must consume a tag or stop.
static void SkipUnknown(mpack_reader_t& r, unsigned int depth = 0) {
  auto tag = mpack_peek_tag(&r);
  if (mpack_reader_error(&r) != mpack_ok) {
    return;
  }
  auto type = mpack_tag_type(&tag);
  if (type != mpack_type_array && type != mpack_type_map) {
    mpack_discard(&r);
    return;
  }
  if (depth >= 32) {
    mpack_reader_flag_error(&r, mpack_error_too_big);
    return;
  }

  if (type == mpack_type_array) {
    auto count = mpack_expect_array(&r);
    while (count-- && mpack_reader_error(&r) == mpack_ok) {
      SkipUnknown(r, depth + 1);
    }
    mpack_done_array(&r);
  } else {
    auto count = mpack_expect_map(&r);
    while (count-- && mpack_reader_error(&r) == mpack_ok) {
      SkipUnknown(r, depth + 1);  // key
      SkipUnknown(r, depth + 1);  // value
    }
    mpack_done_map(&r);
  }
}

// Metadata records currently have at most four fields. Allow room for
// extensions, but stop at the first invalid key or value.
template <typename F>
static void DecodeMap(mpack_reader_t& r, F&& decodeField) {
  auto count = mpack_expect_map_max(&r, 64);
  for (uint32_t i = 0; i < count && mpack_reader_error(&r) == mpack_ok; ++i) {
    std::string key;
    if (mpack_expect_str(&r, &key) != mpack_ok) {
      break;
    }
    decodeField(key);
  }
  mpack_done_map(&r);
}

static SubscriberOptions DecodeSubscriberOptions(mpack_reader_t& r) {
  SubscriberOptions options;
  DecodeMap(r, [&](std::string_view key) {
    if (key == "topicsonly") {
      options.topicsOnly = mpack_expect_bool(&r);
    } else if (key == "all") {
      options.sendAll = mpack_expect_bool(&r);
    } else if (key == "periodic") {
      options.periodic = mpack_expect_float(&r);
    } else if (key == "prefix") {
      options.prefixMatch = mpack_expect_bool(&r);
    } else {
      // TODO: Save other options
      SkipUnknown(r);
    }
  });
  return options;
}

std::optional<std::vector<ClientPublisher>>
wpi::nt::meta::DecodeClientPublishers(std::span<const uint8_t> data) {
  mpack_reader_t r;
  mpack_reader_init_data(&r, data);
  uint32_t numPub = mpack_expect_array_max(&r, 10000);
  std::vector<ClientPublisher> publishers;
  publishers.reserve(numPub);
  for (uint32_t i = 0; i < numPub && mpack_reader_error(&r) == mpack_ok; ++i) {
    ClientPublisher pub;
    DecodeMap(r, [&](std::string_view key) {
      if (key == "uid") {
        pub.uid = mpack_expect_i64(&r);
      } else if (key == "topic") {
        mpack_expect_str(&r, &pub.topic);
      } else {
        SkipUnknown(r);
      }
    });
    publishers.emplace_back(std::move(pub));
  }
  mpack_done_array(&r);
  if (mpack_reader_destroy(&r) == mpack_ok) {
    return {std::move(publishers)};
  } else {
    return {};
  }
}

std::optional<std::vector<ClientSubscriber>>
wpi::nt::meta::DecodeClientSubscribers(std::span<const uint8_t> data) {
  mpack_reader_t r;
  mpack_reader_init_data(&r, data);
  uint32_t numSub = mpack_expect_array_max(&r, 10000);
  std::vector<ClientSubscriber> subscribers;
  subscribers.reserve(numSub);
  for (uint32_t i = 0; i < numSub && mpack_reader_error(&r) == mpack_ok; ++i) {
    ClientSubscriber sub;
    DecodeMap(r, [&](std::string_view key) {
      if (key == "uid") {
        sub.uid = mpack_expect_i64(&r);
      } else if (key == "topics") {
        uint32_t numPrefix = mpack_expect_array_max(&r, 100);
        sub.topics.reserve(numPrefix);
        for (uint32_t k = 0; k < numPrefix; ++k) {
          std::string val;
          if (mpack_expect_str(&r, &val) != mpack_ok) {
            break;
          }
          sub.topics.emplace_back(std::move(val));
        }
        mpack_done_array(&r);
      } else if (key == "options") {
        sub.options = DecodeSubscriberOptions(r);
      } else {
        SkipUnknown(r);
      }
    });
    subscribers.emplace_back(std::move(sub));
  }
  mpack_done_array(&r);
  if (mpack_reader_destroy(&r) == mpack_ok) {
    return {std::move(subscribers)};
  } else {
    return {};
  }
}

std::optional<std::vector<TopicPublisher>> wpi::nt::meta::DecodeTopicPublishers(
    std::span<const uint8_t> data) {
  mpack_reader_t r;
  mpack_reader_init_data(&r, data);
  uint32_t numPub = mpack_expect_array_max(&r, 1000);
  std::vector<TopicPublisher> publishers;
  publishers.reserve(numPub);
  for (uint32_t i = 0; i < numPub && mpack_reader_error(&r) == mpack_ok; ++i) {
    TopicPublisher pub;
    DecodeMap(r, [&](std::string_view key) {
      if (key == "pubuid") {
        pub.pubuid = mpack_expect_i64(&r);
      } else if (key == "client") {
        mpack_expect_str(&r, &pub.client);
      } else {
        SkipUnknown(r);
      }
    });
    publishers.emplace_back(std::move(pub));
  }
  mpack_done_array(&r);
  if (mpack_reader_destroy(&r) == mpack_ok) {
    return {std::move(publishers)};
  } else {
    return {};
  }
}

std::optional<std::vector<TopicSubscriber>>
wpi::nt::meta::DecodeTopicSubscribers(std::span<const uint8_t> data) {
  mpack_reader_t r;
  mpack_reader_init_data(&r, data);
  uint32_t numSub = mpack_expect_array_max(&r, 1000);
  std::vector<TopicSubscriber> subscribers;
  subscribers.reserve(numSub);
  for (uint32_t i = 0; i < numSub && mpack_reader_error(&r) == mpack_ok; ++i) {
    TopicSubscriber sub;
    DecodeMap(r, [&](std::string_view key) {
      if (key == "subuid") {
        sub.subuid = mpack_expect_i64(&r);
      } else if (key == "client") {
        mpack_expect_str(&r, &sub.client);
      } else if (key == "options") {
        sub.options = DecodeSubscriberOptions(r);
      } else {
        SkipUnknown(r);
      }
    });
    subscribers.emplace_back(std::move(sub));
  }
  mpack_done_array(&r);
  if (mpack_reader_destroy(&r) == mpack_ok) {
    return {std::move(subscribers)};
  } else {
    return {};
  }
}

std::optional<std::vector<Client>> wpi::nt::meta::DecodeClients(
    std::span<const uint8_t> data) {
  mpack_reader_t r;
  mpack_reader_init_data(&r, data);
  uint32_t numClients = mpack_expect_array_max(&r, 100);
  std::vector<Client> clients;
  clients.reserve(numClients);
  for (uint32_t i = 0; i < numClients && mpack_reader_error(&r) == mpack_ok;
       ++i) {
    Client client;
    DecodeMap(r, [&](std::string_view key) {
      if (key == "id") {
        mpack_expect_str(&r, &client.id);
      } else if (key == "conn") {
        mpack_expect_str(&r, &client.conn);
      } else if (key == "ver") {
        client.version = mpack_expect_u16(&r);
      } else {
        SkipUnknown(r);
      }
    });
    clients.emplace_back(std::move(client));
  }
  mpack_done_array(&r);
  if (mpack_reader_destroy(&r) == mpack_ok) {
    return {std::move(clients)};
  } else {
    return {};
  }
}
