// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/datalog/DataLogBackgroundWriter.hpp"

#ifndef _WIN32
#include <unistd.h>
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <random>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "wpi/util/Errno.hpp"
#include "wpi/util/Logger.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/string.hpp"

using namespace wpi::log;

static constexpr uintmax_t MIN_FREE_SPACE = 5 * 1024 * 1024;

static std::string FormatBytesSize(uintmax_t value) {
  static constexpr uintmax_t KIB = 1024;
  static constexpr uintmax_t MIB = KIB * 1024;
  static constexpr uintmax_t GIB = MIB * 1024;
  if (value >= GIB) {
    return std::format("{:.1f} GiB", static_cast<double>(value) / GIB);
  } else if (value >= MIB) {
    return std::format("{:.1f} MiB", static_cast<double>(value) / MIB);
  } else if (value >= KIB) {
    return std::format("{:.1f} KiB", static_cast<double>(value) / KIB);
  } else {
    return std::format("{} B", value);
  }
}

struct DataLogBackgroundWriter::WriterThreadState {
  explicit WriterThreadState(std::string_view dir)
      : dirPath{dir.empty() ? "." : dir} {}
  WriterThreadState(const WriterThreadState&) = delete;
  WriterThreadState& operator=(const WriterThreadState&) = delete;
  ~WriterThreadState() { Close(); }

  void Close() {
    if (f != WPI_INVALID_FILE) {
      fs::CloseFile(f);
      f = WPI_INVALID_FILE;
    }
  }

  void SetFilename(std::string_view fn) {
    baseFilename = fn;
    filename = fn;
    path = dirPath / filename;
    segmentCount = 1;
  }

  void IncrementFilename() {
    fs::path basePath{baseFilename};
    filename = std::format("{}.{}{}", basePath.stem().string(), ++segmentCount,
                           basePath.extension().string());
    path = dirPath / filename;
  }

  fs::path dirPath;
  std::string baseFilename;
  std::string filename;
  fs::path path;
  fs::file_t f = WPI_INVALID_FILE;
  uintmax_t freeSpace = UINTMAX_MAX;
  int segmentCount = 1;
  int freeSpaceCount = 0;
  int checkExistCount = 0;
  uintmax_t written = 0;
  bool blocked = false;
};

DataLogBackgroundWriter::DataLogBackgroundWriter(std::string_view dir,
                                                 std::string_view filename,
                                                 double period,
                                                 std::string_view extraHeader)
    : DataLogBackgroundWriter{s_defaultMessageLog, dir, filename, period,
                              extraHeader} {}

DataLogBackgroundWriter::DataLogBackgroundWriter(wpi::util::Logger& msglog,
                                                 std::string_view dir,
                                                 std::string_view filename,
                                                 double period,
                                                 std::string_view extraHeader)
    : DataLog{msglog, extraHeader},
      m_period{period < 0.0 ? 0.0 : period},
      m_dir{dir.empty() ? "." : dir} {
  m_beforeChanges.emplace();  // Only file writers can rotate with pending data.
  StartFile();
  m_requests.push({Request::OPEN, std::string{filename}});
  m_thread = std::thread{[this, dir = m_dir] {
    WriterThreadState file{dir};
    WriterThreadMain(&file, {});
  }};
}

DataLogBackgroundWriter::DataLogBackgroundWriter(
    std::function<void(std::span<const uint8_t> data)> write, double period,
    std::string_view extraHeader)
    : DataLogBackgroundWriter{s_defaultMessageLog, std::move(write), period,
                              extraHeader} {}

DataLogBackgroundWriter::DataLogBackgroundWriter(
    wpi::util::Logger& msglog,
    std::function<void(std::span<const uint8_t> data)> write, double period,
    std::string_view extraHeader)
    : DataLog{msglog, extraHeader}, m_period{period < 0.0 ? 0.0 : period} {
  StartFile();
  m_thread = std::thread{
      [this, write = std::move(write)] { WriterThreadMain(nullptr, write); }};
}

DataLogBackgroundWriter::~DataLogBackgroundWriter() {
  {
    std::scoped_lock lock{m_mutex};
    m_shutdown = true;
    m_pending.flush = true;
  }
  m_cond.notify_one();
  m_thread.join();
}

void DataLogBackgroundWriter::SetFilename(std::string_view filename) {
  {
    std::scoped_lock lock{m_mutex};
    if (m_shutdown) {
      return;
    }
    m_pending.filename = filename;
  }
  m_cond.notify_one();
}

void DataLogBackgroundWriter::SetDir(std::string_view dir, uint64_t maxSize) {
  {
    std::scoped_lock lock{m_mutex};
    if (m_shutdown || m_dir.empty() || m_state == State::STOPPED) {
      return;
    }
    m_pending.dir = dir.empty() ? "." : dir;
    m_pending.maxTransferSize = maxSize;
    m_pending.flush = true;
  }
  m_cond.notify_one();
}

std::string DataLogBackgroundWriter::GetDir() const {
  std::scoped_lock lock{m_mutex};
  return m_dir;
}

void DataLogBackgroundWriter::Flush() {
  {
    std::scoped_lock lock{m_mutex};
    if (m_shutdown) {
      return;
    }
    m_pending.flush = true;
  }
  m_cond.notify_one();
}

void DataLogBackgroundWriter::Resume() {
  std::scoped_lock lock{m_mutex};
  // A failure logger may call Resume() during the final drain.
  if (m_shutdown) {
    return;
  }
  m_paused = false;
  if (m_state == State::RUNNING) {
    // An automatic retry may already be opening the file.
    if (m_streamState == StreamState::SUSPENDED) {
      m_blocked = false;
    }
    return;
  }
  m_state = State::RUNNING;
  m_blocked = false;
  // A completed close needs a new header. A failed open still has one.
  if (m_streamState == StreamState::INACTIVE) {
    StartNewFileLocked();
  }
  m_requests.push({Request::OPEN, std::exchange(m_pending.filename, {})});
  m_cond.notify_one();
}

void DataLogBackgroundWriter::Stop() {
  std::scoped_lock lock{m_mutex};
  if (m_shutdown || m_state == State::STOPPED) {
    return;
  }
  m_paused = true;
  if (m_dir.empty()) {
    // The callback has one continuous stream and gets EOF only at shutdown.
    m_pending.flush = true;
  } else {
    if (m_pending.flush) {
      // An open may still be in flight. Retry only if it fails before CLOSE.
      m_requests.push({Request::RETRY, std::move(m_pending.filename)});
    }
    m_state = State::STOPPED;
    m_requests.push({Request::CLOSE});
    m_pending = {};
  }
  m_cond.notify_one();
}

static bool WriteToFile(fs::file_t f, std::span<const uint8_t> data,
                        std::string_view filename, wpi::util::Logger& msglog) {
  do {
#ifdef _WIN32
    DWORD ret;
    if (!WriteFile(f, data.data(), data.size(), &ret, nullptr)) {
      WPI_ERROR(msglog, "Error writing to log file '{}': {}", filename,
                GetLastError());
      return false;
    }
#else
    ssize_t ret = ::write(f, data.data(), data.size());
    if (ret < 0) {
      // If it's a recoverable error, swallow it and retry the write
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
        continue;
      }

      // Otherwise it's a non-recoverable error; quit trying
      WPI_ERROR(msglog, "Error writing to log file '{}': {}", filename,
                std::strerror(errno));
      return false;
    }
#endif

    if (ret == 0 && !data.empty()) {
      WPI_ERROR(msglog, "No progress writing to log file '{}'", filename);
      return false;
    }
    // The write may have written some or all of the data
    data = data.subspan(ret);
  } while (data.size() > 0);
  return true;
}

static std::string MakeRandomFilename() {
  // build random filename
  thread_local std::mt19937 rng{std::random_device{}()};
  std::uniform_int_distribution<int> dist(0, 15);
  const char* v = "0123456789abcdef";
  std::string filename = "wpilog_";
  for (int i = 0; i < 16; i++) {
    filename += v[dist(rng)];
  }
  filename += ".wpilog";
  return filename;
}

void DataLogBackgroundWriter::TransferLogFile(WriterThreadState& state,
                                              std::string dir,
                                              uint64_t maxSize) {
  // A failed drain may have left a partial record or even a partial header.
  if (state.f == WPI_INVALID_FILE || state.blocked || state.dirPath == dir) {
    return;
  }
  std::error_code ec;
  auto size = fs::file_size(state.path, ec);
  if (ec || size > maxSize) {
    return;
  }
  auto space = fs::space(dir, ec);
  if (ec || space.available < MIN_FREE_SPACE ||
      size > space.available - MIN_FREE_SPACE) {
    return;
  }

  fs::ifstream source{state.path, std::ios::binary};
  if (!source) {
    return;
  }
  auto newPath = fs::path{dir} / state.filename;
  // Keep the original open until the entire copy is safely on the destination.
  auto dest = fs::OpenFileForWrite(newPath, ec, fs::CD_CreateNew, fs::OF_None);
  if (ec) {
    WPI_ERROR(m_msglog, "Could not transfer log to '{}': {}", newPath.string(),
              ec.message());
    return;
  }
  bool success = true;
  std::array<uint8_t, 64 * 1024> buffer;
  for (uintmax_t remaining = size; remaining != 0;) {
    auto count = std::min<uintmax_t>(remaining, buffer.size());
    if (!source.read(reinterpret_cast<char*>(buffer.data()), count) ||
        !WriteToFile(dest, std::span{buffer}.first(count), newPath.string(),
                     m_msglog)) {
      success = false;
      break;
    }
    remaining -= count;
  }
  source.close();
  if (success) {
#ifdef _WIN32
    success = FlushFileBuffers(dest);
#elif defined(__linux__)
    success = ::fdatasync(dest) == 0;
#else
    success = ::fsync(dest) == 0;
#endif
  }
  if (!success) {
    WPI_ERROR(m_msglog, "Could not transfer log to '{}'", newPath.string());
    fs::CloseFile(dest);
    fs::remove(newPath, ec);
    return;
  }

  state.Close();
  state.f = dest;
  if (!fs::remove(state.path, ec)) {
    WPI_WARNING(m_msglog, "Could not remove old log file '{}': {}",
                state.path.string(), ec.message());
  }
  state.dirPath = dir;
  state.path = std::move(newPath);
  state.freeSpace = space.available - size;
  state.freeSpaceCount = 0;
  WPI_INFO(m_msglog, "Transferred log to '{}'", state.path.string());

  std::scoped_lock lock{m_mutex};
  m_dir = std::move(dir);
}

void DataLogBackgroundWriter::BufferHalfFull() {
  // DataLog already holds m_mutex when it asks for a drain.
  m_pending.flush = true;
  m_cond.notify_one();
}

bool DataLogBackgroundWriter::BufferFull() {
  // Report this on the worker after releasing the record lock.
  return true;
}

void DataLogBackgroundWriter::SuspendFileLocked() {
  // Repeated failed retries must retain the last definitions actually emitted.
  if (m_streamState == StreamState::ACTIVE) {
    *m_beforeChanges = m_entries;
    m_streamState = StreamState::SUSPENDED;
  }
  m_blocked = true;
}

void DataLogBackgroundWriter::StartLogFile(WriterThreadState& state, bool retry,
                                           std::string_view pendingRename) {
  std::error_code ec;
  state.checkExistCount = 0;
  state.written = 0;
  state.freeSpaceCount = 0;
  state.blocked = false;

  if (state.filename.empty()) {
    state.SetFilename(MakeRandomFilename());
  }
  // get free space
  auto freeSpaceInfo = fs::space(state.dirPath, ec);
  if (!ec) {
    state.freeSpace = freeSpaceInfo.available;
  } else {
    state.freeSpace = UINTMAX_MAX;
  }
  if (state.freeSpace >= MIN_FREE_SPACE) {
    // A failed fallback must leave the segment name and counter intact.
    auto path = state.path;
    std::string fallback;
    for (int i = 0; i < 5; ++i) {
      // open file for append
#ifdef _WIN32
      // WIN32 doesn't allow combination of CreateNew and Append
      state.f = fs::OpenFileForWrite(path, ec, fs::CD_CreateNew, fs::OF_None);
#else
      state.f = fs::OpenFileForWrite(path, ec, fs::CD_CreateNew, fs::OF_Append);
#endif
      if (ec) {
        if (retry) {
          // A new name can help with a bad filename even on a timed retry.
          if (!fs::is_directory(state.dirPath, ec)) {
            break;
          }
        } else {
          WPI_ERROR(m_msglog, "Could not open log file '{}': {}", path.string(),
                    ec.message());
        }
        // try again with random filename
        fallback = MakeRandomFilename();
        path = state.dirPath / fallback;
      } else {
        if (!fallback.empty()) {
          state.SetFilename(fallback);
        }
        break;
      }
    }

    if (state.f != WPI_INVALID_FILE) {
      {
        std::scoped_lock lock{m_mutex};
        if (m_streamState == StreamState::SUSPENDED) {
          ResumeFileLocked();
          m_blocked = false;
        }
        // Restoring buffered records can skip the half-full notification,
        // and a failed open may already have consumed an earlier flush.
        if (m_requests.empty() &&
            (retry || m_outgoing.size() >= MAX_BUFFER_COUNT / 2)) {
          m_pending.flush = true;
        }
      }
      WPI_INFO(m_msglog, "Logging to '{}' ({} free space)", state.path.string(),
               FormatBytesSize(state.freeSpace));
      return;
    }
  }

  // A failed rotation cannot perform the rename after opening the segment.
  if (!pendingRename.empty() && pendingRename != state.filename) {
    state.SetFilename(pendingRename);
  }
  // The logger may immediately request a retry.
  {
    std::scoped_lock lock{m_mutex};
    if (m_requests.empty()) {
      SuspendFileLocked();
      m_state = State::RETRYING;
    }
  }
  if (retry) {
    return;
  }
  if (state.freeSpace < MIN_FREE_SPACE) {
    WPI_ERROR(m_msglog,
              "Insufficient free space ({} available), no log being saved",
              FormatBytesSize(state.freeSpace));
  } else {
    WPI_ERROR(m_msglog, "Could not open log file, no log being saved");
  }
}

void DataLogBackgroundWriter::WriteBuffers(WriterThreadState& state,
                                           std::span<const Buffer> buffers) {
  if (buffers.empty() || state.blocked) {
    return;
  }
  std::error_code ec;
  // update free space every 10 flushes (in case other things are writing)
  if (++state.freeSpaceCount >= 10) {
    state.freeSpaceCount = 0;
    auto freeSpaceInfo = fs::space(state.dirPath, ec);
    if (!ec) {
      state.freeSpace = freeSpaceInfo.available;
    } else {
      state.freeSpace = UINTMAX_MAX;
    }
  }

  // write buffers to file
  for (auto&& buf : buffers) {
    // stop writing when we go below the minimum free space
    state.freeSpace -= buf.GetData().size();
    state.written += buf.GetData().size();
    if (state.freeSpace < MIN_FREE_SPACE) {
      [[unlikely]] WPI_ERROR(
          m_msglog, "Stopped logging due to low free space ({} available)",
          FormatBytesSize(state.freeSpace));
      state.blocked = true;
      break;
    }
    if (!WriteToFile(state.f, buf.GetData(), state.filename, m_msglog)) {
      [[unlikely]] state.blocked = true;
      break;
    }
  }

  // sync to storage
#if defined(__linux__)
  if (!state.blocked &&
      wpi::util::sys::RetryAfterSignal(-1, ::fdatasync, state.f) != 0) {
    [[unlikely]] WPI_ERROR(m_msglog, "Error syncing log file '{}': {}",
                           state.filename, std::strerror(errno));
    state.blocked = true;
  }
#elif defined(__APPLE__)
  if (!state.blocked &&
      wpi::util::sys::RetryAfterSignal(-1, ::fsync, state.f) != 0) {
    [[unlikely]] WPI_ERROR(m_msglog, "Error syncing log file '{}': {}",
                           state.filename, std::strerror(errno));
    state.blocked = true;
  }
#endif
  if (state.blocked) {
    std::scoped_lock lock{m_mutex};
    if (m_requests.empty() && m_state == State::RUNNING) {
      m_blocked = true;
    }
  }
}

DataLogBackgroundWriter::Request DataLogBackgroundWriter::WaitForRequest() {
  std::unique_lock lock{m_mutex};
  auto hasUpdate = [this] {
    return (m_state != State::STOPPED && m_pending.flush) ||
           (m_state == State::RUNNING &&
            (!m_pending.filename.empty() || !m_pending.dir.empty()));
  };
  auto ready = [&] { return !m_requests.empty() || hasUpdate() || m_shutdown; };
  if (m_state == State::STOPPED) {
    m_cond.wait(lock, ready);
  } else if (m_state == State::RETRYING) {
    // Match the normal ten-period existence check, with a floor for writers
    // configured to flush continuously.
    auto delay = std::chrono::duration<double>{(std::max)(0.1, 10 * m_period)};
    if (!m_cond.wait_for(lock, delay, ready)) {
      m_pending.flush = true;
    }
  } else if (!m_cond.wait_for(lock, std::chrono::duration<double>{m_period},
                              ready)) {
    m_pending.flush = true;
  }

  // Process every queued transition before applying updates to the last file.
  if (!m_requests.empty()) {
    auto request = std::move(m_requests.front());
    m_requests.pop();
    return request;
  }
  if (hasUpdate()) {
    if (m_state == State::RETRYING) {
      // Consume the flush before opening. Only success re-arms it, so a
      // failed final attempt can go straight to shutdown.
      m_state = State::RUNNING;
      m_pending.flush = false;
      return {Request::RETRY, std::exchange(m_pending.filename, {})};
    }
    return std::exchange(m_pending, {});
  }
  return {Request::SHUTDOWN};
}

void DataLogBackgroundWriter::UpdateLogFile(WriterThreadState& state,
                                            std::string_view filename) {
  std::error_code ec;
  bool deleted = false;
  if (++state.checkExistCount >= 10) {
    state.checkExistCount = 0;
    deleted = !fs::exists(state.path, ec) && !ec;
  }
  if (deleted || state.written > 1800000000ull) {
    {
      std::scoped_lock lock{m_mutex};
      if (!m_requests.empty()) {
        return;  // A stop is already pending.
      }
      // Before the first write the original header is still buffered.
      if (state.written != 0) {
        StartNewFileLocked();
      }
    }
    state.Close();
    state.IncrementFilename();
    WPI_INFO(m_msglog, "{}, starting new file '{}'",
             deleted ? "Log file deleted" : "Log file reached 1.8 GB",
             state.filename);
    StartLogFile(state, false, filename);
  }

  if (filename.empty() || filename == state.filename ||
      state.f == WPI_INVALID_FILE) {
    return;
  }
  fs::rename(state.path, state.dirPath / filename, ec);
  if (ec) {
    WPI_ERROR(m_msglog, "Could not rename log file from '{}' to '{}': {}",
              state.filename, filename, ec.message());
  } else {
    WPI_INFO(m_msglog, "Renamed log file from '{}' to '{}'", state.filename,
             filename);
    state.SetFilename(filename);
  }
}

void DataLogBackgroundWriter::WriterThreadMain(
    WriterThreadState* file,
    const std::function<void(std::span<const uint8_t>)>& write) {
  std::vector<Buffer> buffers;
  auto drain = [&](bool closing) {
    bool overflow;
    {
      std::scoped_lock lock{m_mutex};
      if (file && file->f == WPI_INVALID_FILE) {
        // A close queued during a failed open may be the last request.
        if (closing && m_requests.empty()) {
          SuspendFileLocked();
        }
        return;
      }
      if (file && file->blocked && !m_requests.empty()) {
        // A restart can already be accepting data. Keep it for the next
        // file, including changes to the definitions since the last drain.
        if (closing) {
          StartNewFileLocked();
        }
        return;
      }
      overflow = m_bufferFull;
      FlushBufsLocked(&buffers);
      if (closing) {
        // Snapshot definitions at the same boundary as the data. If there's
        // no queued restart, Resume() will prepare the next header instead.
        m_streamState = StreamState::INACTIVE;
        if (!m_requests.empty()) {
          StartNewFileLocked();
        }
      }
    }

    if (overflow) {
      WPI_ERROR(m_msglog,
                "outgoing buffers exceeded threshold, pausing logging--"
                "consider flushing to disk more frequently (smaller period)");
    }
    if (file) {
      WriteBuffers(*file, buffers);
    } else {
      for (const auto& buf : buffers) {
        if (!buf.GetData().empty()) {
          write(buf.GetData());
        }
      }
    }
    ReleaseBufs(&buffers);
  };

  for (;;) {
    auto request = WaitForRequest();
    switch (request.action) {
      case Request::RETRY:
        if (file->f != WPI_INVALID_FILE) {
          break;  // CLOSE will flush the successfully opened file.
        }
        [[fallthrough]];
      case Request::OPEN:
        // Keep the failed segment on a retry, including an explicit Resume().
        if (!request.filename.empty() && request.filename != file->filename) {
          file->SetFilename(request.filename);
        }
        StartLogFile(*file, request.action == Request::RETRY);
        break;
      case Request::CLOSE:
        drain(true);
        file->Close();
        file->SetFilename({});
        break;
      case Request::UPDATE:
        if (file) {
          UpdateLogFile(*file, request.filename);
        }
        // A retry may have consumed the transfer's original flush request.
        if (request.flush || !request.dir.empty()) {
          drain(false);
        }
        if (file && !request.dir.empty()) {
          TransferLogFile(*file, std::move(request.dir),
                          request.maxTransferSize);
        }
        break;
      case Request::SHUTDOWN:
        if (write) {
          write({});  // indicate EOF
        }
        return;
    }
  }
}

extern "C" {

struct WPI_DataLog* WPI_DataLog_CreateBackgroundWriter(
    const struct WPI_String* dir, const struct WPI_String* filename,
    double period, const struct WPI_String* extraHeader) {
  return reinterpret_cast<WPI_DataLog*>(new DataLogBackgroundWriter{
      wpi::util::to_string_view(dir), wpi::util::to_string_view(filename),
      period, wpi::util::to_string_view(extraHeader)});
}

struct WPI_DataLog* WPI_DataLog_CreateBackgroundWriter_Func(
    void (*write)(void* ptr, const uint8_t* data, size_t len), void* ptr,
    double period, const struct WPI_String* extraHeader) {
  return reinterpret_cast<WPI_DataLog*>(new DataLogBackgroundWriter{
      [=](auto data) { write(ptr, data.data(), data.size()); }, period,
      wpi::util::to_string_view(extraHeader)});
}

void WPI_DataLog_SetBackgroundWriterFilename(
    struct WPI_DataLog* datalog, const struct WPI_String* filename) {
  reinterpret_cast<DataLogBackgroundWriter*>(datalog)->SetFilename(
      wpi::util::to_string_view(filename));
}

void WPI_DataLog_SetBackgroundWriterDir(struct WPI_DataLog* datalog,
                                        const struct WPI_String* dir,
                                        uint64_t maxSize) {
  reinterpret_cast<DataLogBackgroundWriter*>(datalog)->SetDir(
      wpi::util::to_string_view(dir), maxSize);
}

void WPI_DataLog_GetBackgroundWriterDir(struct WPI_DataLog* datalog,
                                        struct WPI_String* dir) {
  *dir = wpi::util::alloc_wpi_string(
      reinterpret_cast<DataLogBackgroundWriter*>(datalog)->GetDir());
}

}  // extern "C"
