// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <functional>
#include <queue>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#include "wpi/datalog/DataLog.hpp"
#include "wpi/util/condition_variable.hpp"

namespace wpi::util {
class Logger;
}  // namespace wpi::util

namespace wpi::log {

/**
 * A data log background writer that periodically flushes the data log on a
 * background thread. Construction starts the worker, which opens the file
 * asynchronously. The file may be renamed using SetFilename().
 *
 * The lifetime of this object must be longer than any data log entry objects
 * that refer to it.
 *
 * The data log is periodically flushed to disk.  It can also be explicitly
 * flushed to disk by using the Flush() function.  This operation is, however,
 * non-blocking.
 */
class DataLogBackgroundWriter final : public DataLog {
 public:
  /**
   * Construct a new Data Log.  The log will be initially created with a
   * temporary filename.
   *
   * @param dir directory to store the log
   * @param filename filename to use; if none provided, a random filename is
   *                 generated of the form "wpilog_{}.wpilog"
   * @param period time between automatic flushes to disk, in seconds;
   *               this is a time/storage tradeoff
   * @param extraHeader extra header data
   */
  explicit DataLogBackgroundWriter(std::string_view dir = "",
                                   std::string_view filename = "",
                                   double period = 0.25,
                                   std::string_view extraHeader = "");

  /**
   * Construct a new Data Log.  The log will be initially created with a
   * temporary filename.
   *
   * @param msglog message logger (will be called from separate thread)
   * @param dir directory to store the log
   * @param filename filename to use; if none provided, a random filename is
   *                 generated of the form "wpilog_{}.wpilog"
   * @param period time between automatic flushes to disk, in seconds;
   *               this is a time/storage tradeoff
   * @param extraHeader extra header data
   */
  explicit DataLogBackgroundWriter(wpi::util::Logger& msglog,
                                   std::string_view dir = "",
                                   std::string_view filename = "",
                                   double period = 0.25,
                                   std::string_view extraHeader = "");

  /**
   * Construct a new Data Log that passes its output to the provided function
   * rather than a file.  The write function will be called on a separate
   * background thread and may block.  The write function is called with an
   * empty data array when the thread is terminating.
   *
   * @param write write function
   * @param period time between automatic calls to write, in seconds;
   *               this is a time/storage tradeoff
   * @param extraHeader extra header data
   */
  explicit DataLogBackgroundWriter(
      std::function<void(std::span<const uint8_t> data)> write,
      double period = 0.25, std::string_view extraHeader = "");

  /**
   * Construct a new Data Log that passes its output to the provided function
   * rather than a file.  The write function will be called on a separate
   * background thread and may block.  The write function is called with an
   * empty data array when the thread is terminating.
   *
   * @param msglog message logger (will be called from separate thread)
   * @param write write function
   * @param period time between automatic calls to write, in seconds;
   *               this is a time/storage tradeoff
   * @param extraHeader extra header data
   */
  explicit DataLogBackgroundWriter(
      wpi::util::Logger& msglog,
      std::function<void(std::span<const uint8_t> data)> write,
      double period = 0.25, std::string_view extraHeader = "");

  ~DataLogBackgroundWriter() final;
  DataLogBackgroundWriter(const DataLogBackgroundWriter&) = delete;
  DataLogBackgroundWriter& operator=(const DataLogBackgroundWriter&) = delete;
  DataLogBackgroundWriter(DataLogBackgroundWriter&&) = delete;
  DataLogBackgroundWriter& operator=(const DataLogBackgroundWriter&&) = delete;

  /**
   * Change log filename.
   *
   * @param filename filename
   */
  void SetFilename(std::string_view filename);

  /**
   * Requests transfer of the current log file to another directory on the
   * writer thread. Buffered records are flushed before checking the file size.
   * Logging continues in the new directory after a successful copy; the old
   * file is then removed. On failure or if the file exceeds maxSize, logging
   * continues in the original directory. Existing files are never overwritten.
   *
   * Has no effect on callback writers or stopped logs. A later request replaces
   * any request that has not yet started. Use GetDir() to check for completion.
   *
   * @param dir existing destination directory (empty means current directory)
   * @param maxSize maximum file size to transfer, in bytes
   */
  void SetDir(std::string_view dir, uint64_t maxSize);

  /**
   * Gets the current log directory. Changes only after a successful transfer.
   *
   * @return log directory, or empty string for callback writers
   */
  std::string GetDir() const;

  /**
   * Explicitly flushes the log data to disk.
   */
  void Flush() final;

  /**
   * Pauses appending of data records to the log.  While paused, no data records
   * are saved (e.g. AppendX is a no-op).  Has no effect on entry starts /
   * finishes / metadata changes.
   */
  void Pause() final;

  /**
   * Resumes appending of data records to the log.  If called after Stop(),
   * opens a new file (with random name if SetFilename was not called after
   * Stop()) and appends Start records and schema data values for all previously
   * started entries and schemas. Returns without waiting for I/O. The worker
   * drains and closes each file before opening the next one. Records appended
   * around a restart can appear in either file.
   */
  void Resume() final;

  /**
   * Requests that the background thread drain queued records and close the
   * file. Returns without waiting for file initialization or I/O. Destruction
   * joins the worker and waits for pending writes to finish.
   */
  void Stop() final;

 private:
  struct FileRequest {
    enum Action { OPEN, CLOSE };
    Action action;
    std::string filename = {};  // An empty name on open selects a random one.
  };

  struct WriterThreadState;
  void BufferHalfFull() final;
  bool BufferFull() final;

  void StartLogFile(WriterThreadState& state);
  bool TransferLogFile(WriterThreadState& state, std::string_view dir,
                       uint64_t maxSize);
  void WriterThreadMain(
      WriterThreadState* file,
      const std::function<void(std::span<const uint8_t>)>& write);
  void WriteBuffers(WriterThreadState& file, std::span<const Buffer> buffers);

  wpi::util::condition_variable m_cond;
  std::queue<FileRequest> m_requests;
  bool m_doFlush{false};
  bool m_shutdown{false};
  double m_period;
  std::string m_dir;
  std::string m_newDir;
  uint64_t m_maxTransferSize = 0;
  std::string m_newFilename;
  std::thread m_thread;
};

}  // namespace wpi::log
