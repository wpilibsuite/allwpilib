// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/datalog/DataLog.hpp"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "wpi/util/Endian.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/SmallString.hpp"
#include "wpi/util/print.hpp"
#include "wpi/util/string.hpp"
#include "wpi/util/timestamp.hpp"

using namespace wpi::log;

static constexpr size_t RECORD_MAX_HEADER_SIZE = 17;

static void DefaultLog(unsigned int level, const char* file, unsigned int line,
                       const char* msg) {
  if (level > wpi::util::WPI_LOG_INFO) {
    wpi::util::print(stderr, "DataLog: {}\n", msg);
  } else if (level == wpi::util::WPI_LOG_INFO) {
    wpi::util::print("DataLog: {}\n", msg);
  }
}

wpi::util::Logger DataLog::s_defaultMessageLog{DefaultLog};

template <typename T>
static unsigned int WriteVarInt(uint8_t* buf, T val) {
  unsigned int len = 0;
  do {
    *buf++ = static_cast<unsigned int>(val) & 0xff;
    ++len;
    val >>= 8;
  } while (val != 0);
  return len;
}

static int64_t ToFileTimestamp(int64_t timestamp) {
  int64_t actualTimestamp = timestamp == 0 ? wpi::util::Now() : timestamp;
  return (std::max)(actualTimestamp, int64_t{0}) / 1000;
}

// min size: 4, max size: 17
static unsigned int WriteRecordHeader(uint8_t* buf, uint32_t entry,
                                      int64_t timestamp, uint32_t payloadSize) {
  uint8_t* origbuf = buf++;

  unsigned int entryLen = WriteVarInt(buf, entry);
  buf += entryLen;
  unsigned int payloadLen = WriteVarInt(buf, payloadSize);
  buf += payloadLen;
  unsigned int timestampLen = WriteVarInt(buf, ToFileTimestamp(timestamp));
  buf += timestampLen;
  *origbuf =
      ((timestampLen - 1) << 4) | ((payloadLen - 1) << 2) | (entryLen - 1);
  return buf - origbuf;
}

void DataLog::StartFile() {
  if (m_extraHeader.size() > UINT32_MAX) {
    WPI_ERROR(m_msglog, "extra header is too large for the data log format");
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_streamState == StreamState::INACTIVE) {
    StartNewFileLocked();
  }
}

void DataLog::StartNewFileLocked() {
  if (m_extraHeader.size() > UINT32_MAX) {
    m_streamState = StreamState::INACTIVE;
    return;
  }

  // Grab previously pending writes
  std::vector<Buffer> bufs;
  bufs.swap(m_outgoing);
  m_outgoing.reserve(bufs.size() + 1);

  // File header (version 1.0)
  uint8_t* buf = Reserve(12);
  static const uint8_t header[] = {'W', 'P', 'I', 'L', 'O', 'G', 0, 1};
  std::memcpy(buf, header, 8);
  wpi::util::support::endian::write32le(buf + 8, m_extraHeader.size());
  AppendImpl({reinterpret_cast<const uint8_t*>(m_extraHeader.data()),
              m_extraHeader.size()});

  // Reproduce the definitions in effect at the start of the pending data.
  auto getDefinition = [&](int id) -> const EntryInfo* {
    if (m_beforeChanges) {
      auto it = m_beforeChanges->find(id);
      if (it != m_beforeChanges->end()) {
        return it->second.count == 0 ? nullptr : &it->second;
      }
    }
    auto it = m_entries.find(id);
    return it == m_entries.end() ? nullptr : &it->second;
  };
  for (const auto& [name, id] : m_entryIds) {
    if (auto* entry = getDefinition(id)) {
      AppendStartRecord(id, name, entry->type, entry->metadata, 0);
    }
  }

  // Existing schema data records
  for (const auto& [name, schema] : m_schemas) {
    if (auto* entry = getDefinition(schema.id); entry && entry->hasSchema) {
      StartRecord(schema.id, 0, schema.data.size(), 0);
      AppendImpl(schema.data);
    }
  }

  // Append previously pending writes
  for (auto&& buf : bufs) {
    m_outgoing.emplace_back(std::move(buf));
  }

  m_streamState = StreamState::ACTIVE;
  m_blocked = false;
}

void DataLog::ResumeFileLocked() {
  // A failed open left a complete header and possibly data in the buffers.
  // Mark it active before emitting records, which also call StartRecord().
  m_streamState = StreamState::ACTIVE;
  for (const auto& [name, id] : m_entryIds) {
    auto old = m_beforeChanges->find(id);
    auto current = m_entries.find(id);
    if (old != m_beforeChanges->end()) {
      if (current != m_entries.end() &&
          old->second.type == current->second.type) {
        if (old->second.metadata != current->second.metadata) {
          AppendMetadataRecord(id, current->second.metadata, 0);
        }
        continue;
      }
      AppendFinishRecord(id, 0);
    }
    if (current != m_entries.end()) {
      AppendStartRecord(id, name, current->second.type,
                        current->second.metadata, 0);
    }
  }
  for (const auto& [name, schema] : m_schemas) {
    auto current = m_entries.find(schema.id);
    auto old = m_beforeChanges->find(schema.id);
    if (current != m_entries.end() && current->second.hasSchema &&
        (old == m_beforeChanges->end() || !old->second.hasSchema)) {
      StartRecord(schema.id, 0, schema.data.size(), 0);
      AppendImpl(schema.data);
    }
  }
  m_beforeChanges->clear();
}

void DataLog::PrepareRecordLocked() {
  // Keep unsuccessful retries cheap. Once Resume() accepts records, reconcile
  // the old definitions before the first data record or control change.
  if (m_streamState == StreamState::SUSPENDED && !m_blocked) {
    [[unlikely]] ResumeFileLocked();
  }
}

void DataLog::FlushBufs(std::vector<Buffer>* writeBufs) {
  std::scoped_lock lock{m_mutex};
  FlushBufsLocked(writeBufs);
}

void DataLog::FlushBufsLocked(std::vector<Buffer>* writeBufs) {
  writeBufs->swap(m_outgoing);
  if (m_beforeChanges) {
    m_beforeChanges->clear();
  }
  DoReleaseBufs(&m_outgoing);
  m_bufferFull = false;
}

void DataLog::ReleaseBufs(std::vector<Buffer>* bufs) {
  std::scoped_lock lock{m_mutex};
  DoReleaseBufs(bufs);
}

void DataLog::Pause() {
  std::scoped_lock lock{m_mutex};
  m_paused = true;
}

void DataLog::Resume() {
  std::scoped_lock lock{m_mutex};
  m_paused = false;
}

void DataLog::Stop() {
  std::scoped_lock lock{m_mutex};
  m_streamState = StreamState::INACTIVE;
}

void DataLog::SetBlocked(bool blocked) {
  std::scoped_lock lock{m_mutex};
  m_blocked = blocked;
}

size_t DataLog::GetBufferFreeSpace() const {
  std::scoped_lock lock{m_mutex};
  if (m_streamState == StreamState::INACTIVE || m_paused || m_bufferFull ||
      m_blocked || m_outgoing.size() > MAX_BUFFER_COUNT) {
    return 0;
  }
  size_t freeBuffers = MAX_BUFFER_COUNT - m_outgoing.size();
  return freeBuffers * BLOCK_SIZE +
         (m_outgoing.empty() ? 0 : m_outgoing.back().GetRemaining());
}

void DataLog::BufferHalfFull() {}

bool DataLog::HasSchema(std::string_view name) const {
  std::scoped_lock lock{m_mutex};
  return m_schemas.contains(name);
}

void DataLog::AddSchema(std::string_view name, std::string_view type,
                        std::span<const uint8_t> schema, int64_t timestamp) {
  std::unique_lock lock{m_mutex};
  auto& schemaInfo = m_schemas[name];
  if (schemaInfo.id != 0) {
    return;  // don't add duplicates
  }
  PrepareRecordLocked();
  schemaInfo.data.assign(schema.begin(), schema.end());
  wpi::util::SmallString<128> fullName{"/.schema/"};
  fullName += name;
  int entry = StartImpl(lock, fullName, type, {}, timestamp);

  // inline AppendRaw() without releasing lock
  if (entry <= 0) {
    [[unlikely]] return;  // should never happen, but check anyway
  }
  schemaInfo.id = entry;
  auto& definition = m_entries[entry];
  if (m_streamState == StreamState::ACTIVE && m_beforeChanges) {
    m_beforeChanges->try_emplace(entry, definition);
  }
  definition.hasSchema = true;
  if (m_streamState != StreamState::ACTIVE) {
    [[unlikely]] return;
  }
  StartRecord(entry, timestamp, schema.size(), 0);
  AppendImpl(schema);
}

// Control records use the following format:
// 1-byte type
// 4-byte entry
// rest of data (depending on type)

int DataLog::Start(std::string_view name, std::string_view type,
                   std::string_view metadata, int64_t timestamp) {
  std::unique_lock lock{m_mutex};
  return StartImpl(lock, name, type, metadata, timestamp);
}

int DataLog::StartImpl(std::unique_lock<wpi::util::mutex>& lock,
                       std::string_view name, std::string_view type,
                       std::string_view metadata, int64_t timestamp) {
  auto& id = m_entryIds[name];
  if (id == 0) {
    id = ++m_lastId;
  }
  if (auto it = m_entries.find(id); it != m_entries.end()) {
    auto& entry = it->second;
    if (entry.type != type) {
      auto previousType = entry.type;
      lock.unlock();
      WPI_ERROR(m_msglog,
                "type mismatch for '{}': was '{}', requested '{}'; ignoring",
                name, previousType, type);
      return 0;
    }
    ++entry.count;
    return id;
  }
  PrepareRecordLocked();
  auto& entry = m_entries[id];
  entry.type = type;
  entry.metadata = metadata;
  entry.count = 1;
  if (m_streamState == StreamState::ACTIVE) {
    if (m_beforeChanges) {
      m_beforeChanges->try_emplace(id);
    }
    AppendStartRecord(id, name, type, metadata, timestamp);
  }
  return id;
}

void DataLog::AppendStartRecord(int id, std::string_view name,
                                std::string_view type,
                                std::string_view metadata, int64_t timestamp) {
  size_t strsize = name.size() + type.size() + metadata.size();
  uint8_t* buf = StartRecord(0, timestamp, 5 + 12 + strsize, 5);
  *buf++ = impl::CONTROL_START;
  wpi::util::support::endian::write32le(buf, id);
  AppendStringImpl(name);
  AppendStringImpl(type);
  AppendStringImpl(metadata);
}

void DataLog::DoReleaseBufs(std::vector<Buffer>* bufs) {
  for (auto&& buf : *bufs) {
    buf.Clear();
    if (m_free.size() < MAX_FREE_COUNT) {
      [[likely]] m_free.emplace_back(std::move(buf));
    }
  }
  bufs->resize(0);
}

void DataLog::Finish(int entry, int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  auto it = m_entries.find(entry);
  if (it == m_entries.end()) {
    return;
  }
  if (it->second.count > 1) {
    --it->second.count;
    return;
  }
  PrepareRecordLocked();
  if (m_streamState == StreamState::ACTIVE && m_beforeChanges) {
    m_beforeChanges->try_emplace(entry, std::move(it->second));
  }
  m_entries.erase(it);
  if (m_streamState == StreamState::ACTIVE) {
    AppendFinishRecord(entry, timestamp);
  }
}

void DataLog::AppendFinishRecord(int entry, int64_t timestamp) {
  uint8_t* buf = StartRecord(0, timestamp, 5, 5);
  *buf++ = impl::CONTROL_FINISH;
  wpi::util::support::endian::write32le(buf, entry);
}

void DataLog::SetMetadata(int entry, std::string_view metadata,
                          int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  auto it = m_entries.find(entry);
  if (it == m_entries.end()) {
    return;
  }
  PrepareRecordLocked();
  if (m_streamState == StreamState::ACTIVE && m_beforeChanges) {
    m_beforeChanges->try_emplace(entry, it->second);
  }
  it->second.metadata = metadata;
  if (m_streamState == StreamState::ACTIVE) {
    AppendMetadataRecord(entry, metadata, timestamp);
  }
}

void DataLog::AppendMetadataRecord(int entry, std::string_view metadata,
                                   int64_t timestamp) {
  uint8_t* buf = StartRecord(0, timestamp, 5 + 4 + metadata.size(), 5);
  *buf++ = impl::CONTROL_SET_METADATA;
  wpi::util::support::endian::write32le(buf, entry);
  AppendStringImpl(metadata);
}

uint8_t* DataLog::Reserve(size_t size) {
  assert(size <= BLOCK_SIZE);
  if (m_outgoing.empty() || size > m_outgoing.back().GetRemaining()) {
    if (m_outgoing.size() == MAX_BUFFER_COUNT / 2) {
      [[unlikely]] BufferHalfFull();
    }
    if (m_free.empty()) {
      if (m_outgoing.size() >= MAX_BUFFER_COUNT) {
        [[unlikely]]
        if (!m_bufferFull && BufferFull()) {
          m_bufferFull = true;
        }
      }
      m_outgoing.emplace_back();
    } else {
      m_outgoing.emplace_back(std::move(m_free.back()));
      m_free.pop_back();
    }
  }
  return m_outgoing.back().Reserve(size);
}

uint8_t* DataLog::StartRecord(uint32_t entry, int64_t timestamp,
                              uint32_t payloadSize, size_t reserveSize) {
  PrepareRecordLocked();
  uint8_t* buf = Reserve(RECORD_MAX_HEADER_SIZE + reserveSize);
  auto headerLen = WriteRecordHeader(buf, entry, timestamp, payloadSize);
  m_outgoing.back().Unreserve(RECORD_MAX_HEADER_SIZE - headerLen);
  buf += headerLen;
  return buf;
}

void DataLog::AppendImpl(std::span<const uint8_t> data) {
  while (data.size() > BLOCK_SIZE) {
    uint8_t* buf = Reserve(BLOCK_SIZE);
    std::memcpy(buf, data.data(), BLOCK_SIZE);
    data = data.subspan(BLOCK_SIZE);
  }
  if (!data.empty()) {
    uint8_t* buf = Reserve(data.size());
    std::memcpy(buf, data.data(), data.size());
  }
}

void DataLog::AppendStringImpl(std::string_view str) {
  uint8_t* buf = Reserve(4);
  wpi::util::support::endian::write32le(buf, str.size());
  AppendImpl({reinterpret_cast<const uint8_t*>(str.data()), str.size()});
}

void DataLog::AppendRaw(int entry, std::span<const uint8_t> data,
                        int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  StartRecord(entry, timestamp, data.size(), 0);
  AppendImpl(data);
}

void DataLog::AppendRaw2(int entry,
                         std::span<const std::span<const uint8_t>> data,
                         int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  size_t size = 0;
  for (auto&& chunk : data) {
    size += chunk.size();
  }
  StartRecord(entry, timestamp, size, 0);
  for (auto chunk : data) {
    AppendImpl(chunk);
  }
}

void DataLog::AppendBoolean(int entry, bool value, int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  uint8_t* buf = StartRecord(entry, timestamp, 1, 1);
  buf[0] = value ? 1 : 0;
}

void DataLog::AppendInteger(int entry, int64_t value, int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  uint8_t* buf = StartRecord(entry, timestamp, 8, 8);
  wpi::util::support::endian::write64le(buf, value);
}

void DataLog::AppendFloat(int entry, float value, int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  uint8_t* buf = StartRecord(entry, timestamp, 4, 4);
  if constexpr (std::endian::native == std::endian::little) {
    std::memcpy(buf, &value, 4);
  } else {
    wpi::util::support::endian::write32le(buf, std::bit_cast<uint32_t>(value));
  }
}

void DataLog::AppendDouble(int entry, double value, int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  uint8_t* buf = StartRecord(entry, timestamp, 8, 8);
  if constexpr (std::endian::native == std::endian::little) {
    std::memcpy(buf, &value, 8);
  } else {
    wpi::util::support::endian::write64le(buf, std::bit_cast<uint64_t>(value));
  }
}

void DataLog::AppendString(int entry, std::string_view value,
                           int64_t timestamp) {
  AppendRaw(entry,
            {reinterpret_cast<const uint8_t*>(value.data()), value.size()},
            timestamp);
}

void DataLog::AppendBooleanArray(int entry, std::span<const bool> arr,
                                 int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  StartRecord(entry, timestamp, arr.size(), 0);
  uint8_t* buf;
  while (arr.size() > BLOCK_SIZE) {
    buf = Reserve(BLOCK_SIZE);
    for (auto val : arr.subspan(0, BLOCK_SIZE)) {
      *buf++ = val ? 1 : 0;
    }
    arr = arr.subspan(BLOCK_SIZE);
  }
  buf = Reserve(arr.size());
  for (auto val : arr) {
    *buf++ = val ? 1 : 0;
  }
}

void DataLog::AppendBooleanArray(int entry, std::span<const int> arr,
                                 int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  StartRecord(entry, timestamp, arr.size(), 0);
  uint8_t* buf;
  while (arr.size() > BLOCK_SIZE) {
    buf = Reserve(BLOCK_SIZE);
    for (auto val : arr.subspan(0, BLOCK_SIZE)) {
      *buf++ = val & 1;
    }
    arr = arr.subspan(BLOCK_SIZE);
  }
  buf = Reserve(arr.size());
  for (auto val : arr) {
    *buf++ = val & 1;
  }
}

void DataLog::AppendBooleanArray(int entry, std::span<const uint8_t> arr,
                                 int64_t timestamp) {
  AppendRaw(entry, arr, timestamp);
}

void DataLog::AppendIntegerArray(int entry, std::span<const int64_t> arr,
                                 int64_t timestamp) {
  if constexpr (std::endian::native == std::endian::little) {
    AppendRaw(entry,
              {reinterpret_cast<const uint8_t*>(arr.data()), arr.size() * 8},
              timestamp);
  } else {
    if (entry <= 0) {
      return;
    }
    std::scoped_lock lock{m_mutex};
    if (m_paused || m_bufferFull || m_blocked) {
      [[unlikely]] return;
    }
    StartRecord(entry, timestamp, arr.size() * 8, 0);
    uint8_t* buf;
    while ((arr.size() * 8) > BLOCK_SIZE) {
      buf = Reserve(BLOCK_SIZE);
      for (auto val : arr.subspan(0, BLOCK_SIZE / 8)) {
        wpi::util::support::endian::write64le(buf, val);
        buf += 8;
      }
      arr = arr.subspan(BLOCK_SIZE / 8);
    }
    buf = Reserve(arr.size() * 8);
    for (auto val : arr) {
      wpi::util::support::endian::write64le(buf, val);
      buf += 8;
    }
  }
}

void DataLog::AppendFloatArray(int entry, std::span<const float> arr,
                               int64_t timestamp) {
  if constexpr (std::endian::native == std::endian::little) {
    AppendRaw(entry,
              {reinterpret_cast<const uint8_t*>(arr.data()), arr.size() * 4},
              timestamp);
  } else {
    if (entry <= 0) {
      return;
    }
    std::scoped_lock lock{m_mutex};
    if (m_paused || m_bufferFull || m_blocked) {
      [[unlikely]] return;
    }
    StartRecord(entry, timestamp, arr.size() * 4, 0);
    uint8_t* buf;
    while ((arr.size() * 4) > BLOCK_SIZE) {
      buf = Reserve(BLOCK_SIZE);
      for (auto val : arr.subspan(0, BLOCK_SIZE / 4)) {
        wpi::util::support::endian::write32le(buf,
                                              std::bit_cast<uint32_t>(val));
        buf += 4;
      }
      arr = arr.subspan(BLOCK_SIZE / 4);
    }
    buf = Reserve(arr.size() * 4);
    for (auto val : arr) {
      wpi::util::support::endian::write32le(buf, std::bit_cast<uint32_t>(val));
      buf += 4;
    }
  }
}

void DataLog::AppendDoubleArray(int entry, std::span<const double> arr,
                                int64_t timestamp) {
  if constexpr (std::endian::native == std::endian::little) {
    AppendRaw(entry,
              {reinterpret_cast<const uint8_t*>(arr.data()), arr.size() * 8},
              timestamp);
  } else {
    if (entry <= 0) {
      return;
    }
    std::scoped_lock lock{m_mutex};
    if (m_paused || m_bufferFull || m_blocked) {
      [[unlikely]] return;
    }
    StartRecord(entry, timestamp, arr.size() * 8, 0);
    uint8_t* buf;
    while ((arr.size() * 8) > BLOCK_SIZE) {
      buf = Reserve(BLOCK_SIZE);
      for (auto val : arr.subspan(0, BLOCK_SIZE / 8)) {
        wpi::util::support::endian::write64le(buf,
                                              std::bit_cast<uint64_t>(val));
        buf += 8;
      }
      arr = arr.subspan(BLOCK_SIZE / 8);
    }
    buf = Reserve(arr.size() * 8);
    for (auto val : arr) {
      wpi::util::support::endian::write64le(buf, std::bit_cast<uint64_t>(val));
      buf += 8;
    }
  }
}

void DataLog::AppendStringArray(int entry, std::span<const std::string> arr,
                                int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  // storage: 4-byte array length, each string prefixed by 4-byte length
  // calculate total size
  size_t size = 4;
  for (auto&& str : arr) {
    size += 4 + str.size();
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  uint8_t* buf = StartRecord(entry, timestamp, size, 4);
  wpi::util::support::endian::write32le(buf, arr.size());
  for (auto&& str : arr) {
    AppendStringImpl(str);
  }
}

void DataLog::AppendStringArray(int entry,
                                std::span<const std::string_view> arr,
                                int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  // storage: 4-byte array length, each string prefixed by 4-byte length
  // calculate total size
  size_t size = 4;
  for (auto&& str : arr) {
    size += 4 + str.size();
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  uint8_t* buf = StartRecord(entry, timestamp, size, 4);
  wpi::util::support::endian::write32le(buf, arr.size());
  for (auto&& sv : arr) {
    AppendStringImpl(sv);
  }
}

void DataLog::AppendStringArray(int entry,
                                std::span<const struct WPI_String> arr,
                                int64_t timestamp) {
  if (entry <= 0) {
    return;
  }
  // storage: 4-byte array length, each string prefixed by 4-byte length
  // calculate total size
  size_t size = 4;
  for (auto&& str : arr) {
    size += 4 + str.len;
  }
  std::scoped_lock lock{m_mutex};
  if (m_paused || m_bufferFull || m_blocked) {
    [[unlikely]] return;
  }
  uint8_t* buf = StartRecord(entry, timestamp, size, 4);
  wpi::util::support::endian::write32le(buf, arr.size());
  for (auto&& sv : arr) {
    AppendStringImpl(sv.str);
  }
}

template <typename V1, typename V2>
inline bool UpdateImpl(std::optional<std::vector<V1>>& lastValue,
                       std::span<const V2> data) {
  if (!lastValue || !std::equal(data.begin(), data.end(), lastValue->begin(),
                                lastValue->end())) {
    if (lastValue) {
      lastValue->assign(data.begin(), data.end());
    } else {
      lastValue = std::vector<V1>{data.begin(), data.end()};
    }
    return true;
  }
  return false;
}

template <typename V1>
inline bool UpdateImpl(std::optional<std::vector<V1>>& lastValue,
                       std::span<const bool> data) {
  if (!lastValue || !std::equal(data.begin(), data.end(), lastValue->begin(),
                                lastValue->end(), [](auto a, auto b) {
                                  return a == static_cast<bool>(b);
                                })) {
    if (lastValue) {
      lastValue->assign(data.begin(), data.end());
    } else {
      lastValue = std::vector<V1>{data.begin(), data.end()};
    }
    return true;
  }
  return false;
}

void RawLogEntry::Update(std::span<const uint8_t> data, int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, data)) {
    Append(data, timestamp);
  }
}

void BooleanArrayLogEntry::Update(std::span<const bool> arr,
                                  int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

void BooleanArrayLogEntry::Update(std::span<const int> arr, int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

void BooleanArrayLogEntry::Update(std::span<const uint8_t> arr,
                                  int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

void IntegerArrayLogEntry::Update(std::span<const int64_t> arr,
                                  int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

void FloatArrayLogEntry::Update(std::span<const float> arr, int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

void DoubleArrayLogEntry::Update(std::span<const double> arr,
                                 int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

void StringArrayLogEntry::Update(std::span<const std::string> arr,
                                 int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

void StringArrayLogEntry::Update(std::span<const std::string_view> arr,
                                 int64_t timestamp) {
  std::scoped_lock lock{m_mutex};
  if (UpdateImpl(m_lastValue, arr)) {
    Append(arr, timestamp);
  }
}

extern "C" {

void WPI_DataLog_Release(struct WPI_DataLog* datalog) {
  delete reinterpret_cast<DataLog*>(datalog);
}

void WPI_DataLog_Flush(struct WPI_DataLog* datalog) {
  reinterpret_cast<DataLog*>(datalog)->Flush();
}

void WPI_DataLog_Pause(struct WPI_DataLog* datalog) {
  reinterpret_cast<DataLog*>(datalog)->Pause();
}

void WPI_DataLog_Resume(struct WPI_DataLog* datalog) {
  reinterpret_cast<DataLog*>(datalog)->Resume();
}

void WPI_DataLog_Stop(struct WPI_DataLog* datalog) {
  reinterpret_cast<DataLog*>(datalog)->Stop();
}

size_t WPI_DataLog_GetBufferFreeSpace(struct WPI_DataLog* datalog) {
  return reinterpret_cast<DataLog*>(datalog)->GetBufferFreeSpace();
}

int WPI_DataLog_Start(struct WPI_DataLog* datalog,
                      const struct WPI_String* name,
                      const struct WPI_String* type,
                      const struct WPI_String* metadata, int64_t timestamp) {
  return reinterpret_cast<DataLog*>(datalog)->Start(
      wpi::util::to_string_view(name), wpi::util::to_string_view(type),
      wpi::util::to_string_view(metadata), timestamp);
}

void WPI_DataLog_Finish(struct WPI_DataLog* datalog, int entry,
                        int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->Finish(entry, timestamp);
}

void WPI_DataLog_SetMetadata(struct WPI_DataLog* datalog, int entry,
                             const struct WPI_String* metadata,
                             int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->SetMetadata(
      entry, wpi::util::to_string_view(metadata), timestamp);
}

void WPI_DataLog_AppendRaw(struct WPI_DataLog* datalog, int entry,
                           const uint8_t* data, size_t len, int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendRaw(entry, {data, len}, timestamp);
}

void WPI_DataLog_AppendBoolean(struct WPI_DataLog* datalog, int entry,
                               int value, int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendBoolean(entry, value, timestamp);
}

void WPI_DataLog_AppendInteger(struct WPI_DataLog* datalog, int entry,
                               int64_t value, int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendInteger(entry, value, timestamp);
}

void WPI_DataLog_AppendFloat(struct WPI_DataLog* datalog, int entry,
                             float value, int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendFloat(entry, value, timestamp);
}

void WPI_DataLog_AppendDouble(struct WPI_DataLog* datalog, int entry,
                              double value, int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendDouble(entry, value, timestamp);
}

void WPI_DataLog_AppendString(struct WPI_DataLog* datalog, int entry,
                              const struct WPI_String* value,
                              int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendString(
      entry, {value->str, value->len}, timestamp);
}

void WPI_DataLog_AppendBooleanArray(struct WPI_DataLog* datalog, int entry,
                                    const int* arr, size_t len,
                                    int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendBooleanArray(entry, {arr, len},
                                                          timestamp);
}

void WPI_DataLog_AppendBooleanArrayByte(struct WPI_DataLog* datalog, int entry,
                                        const uint8_t* arr, size_t len,
                                        int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendBooleanArray(entry, {arr, len},
                                                          timestamp);
}

void WPI_DataLog_AppendIntegerArray(struct WPI_DataLog* datalog, int entry,
                                    const int64_t* arr, size_t len,
                                    int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendIntegerArray(entry, {arr, len},
                                                          timestamp);
}

void WPI_DataLog_AppendFloatArray(struct WPI_DataLog* datalog, int entry,
                                  const float* arr, size_t len,
                                  int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendFloatArray(entry, {arr, len},
                                                        timestamp);
}

void WPI_DataLog_AppendDoubleArray(struct WPI_DataLog* datalog, int entry,
                                   const double* arr, size_t len,
                                   int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendDoubleArray(entry, {arr, len},
                                                         timestamp);
}

void WPI_DataLog_AppendStringArray(struct WPI_DataLog* datalog, int entry,
                                   const struct WPI_String* arr, size_t len,
                                   int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AppendStringArray(entry, {arr, len},
                                                         timestamp);
}

void WPI_DataLog_AddSchemaString(struct WPI_DataLog* datalog,
                                 const struct WPI_String* name,
                                 const struct WPI_String* type,
                                 const struct WPI_String* schema,
                                 int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AddSchema(
      wpi::util::to_string_view(name), wpi::util::to_string_view(type),
      wpi::util::to_string_view(schema), timestamp);
}

void WPI_DataLog_AddSchema(struct WPI_DataLog* datalog,
                           const struct WPI_String* name,
                           const struct WPI_String* type, const uint8_t* schema,
                           size_t schema_len, int64_t timestamp) {
  reinterpret_cast<DataLog*>(datalog)->AddSchema(
      wpi::util::to_string_view(name), wpi::util::to_string_view(type),
      std::span<const uint8_t>{schema, schema_len}, timestamp);
}

}  // extern "C"
