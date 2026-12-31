// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <span>
#include <string>

#include "Sftp.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/function_ref.hpp"

namespace sftp {

namespace detail {

/** Stages one download alongside its destination. */
class LocalDownload {
 public:
  /**
   * Creates an exclusive temporary file.
   *
   * @param destination Path to publish after a successful transfer.
   */
  explicit LocalDownload(const fs::path& destination);
  LocalDownload(const LocalDownload&) = delete;
  LocalDownload& operator=(const LocalDownload&) = delete;

  /** Discards any unpublished temporary file. */
  ~LocalDownload();

  /**
   * Appends a chunk to the temporary file.
   *
   * @param data Downloaded bytes.
   */
  void Write(std::span<const char> data);

  /** Closes and publishes the download without replacing an existing file. */
  void Publish();

  /** Reopens the published file and checks its identity for verification. */
  void BeginVerification();

  /**
   * Compares the next chunk with the saved copy.
   *
   * @param data Bytes read from the reopened remote path.
   */
  void Verify(std::span<const char> data);

  /** Rechecks the destination and closes the verified file. */
  void FinishVerification();

 private:
  fs::path m_destination;
  fs::path m_temp;
  std::string m_buffer;
  int m_fd = -1;
  uint64_t m_device = 0;
  uint64_t m_inode = 0;
  uint64_t m_size = 0;
  int64_t m_mtimeSeconds = 0;
  int64_t m_mtimeNanoseconds = 0;
};

}  // namespace detail

/**
 * Publishes a complete log snapshot without overwriting a local file. Automatic
 * deletion requires a complete read through EOF and a second pass to verify the
 * saved contents. A failed transfer discards the partial local file. A failed
 * verification or deletion preserves the completed local file.
 *
 * @param session Connected SFTP session.
 * @param entry Remote directory entry selected for download.
 * @param remoteFilename Remote path to read.
 * @param localFilename Local path to create.
 * @param deleteAfter Whether to remove the remote file after a successful copy.
 * @param progress Reports copy and verification progress and returns false to
 *     cancel.
 */
template <typename SessionT>
void DownloadFile(SessionT& session, const DirectoryEntry& entry,
                  const std::string& remoteFilename,
                  const fs::path& localFilename, bool deleteAfter,
                  wpi::util::function_ref<bool(float)> progress) {
  detail::LocalDownload download{localFilename};

  // A copy-only snapshot can stop at the listed size even if logging continues.
  // For deletion, read through EOF to detect growth even for an empty listing.
  uint64_t size = entry.attrs.filesize;
  float copyFraction = deleteAfter ? 0.5f : 1.0f;
  uint64_t total = 0;
  auto writeChunk = [&](std::span<const char> data) {
    if (data.size() > size - total) {
      throw Exception{"remote file grew during download", false};
    }
    download.Write(data);
    total += data.size();
    if (!progress(copyFraction * static_cast<float>(total) / size)) {
      throw Exception{"download canceled", false};
    }
  };
  session.ReadFile(remoteFilename, writeChunk, deleteAfter ? UINT64_MAX : size);
  if (total != size) {
    throw Exception{"unexpected end of file", false};
  }
  download.Publish();

  if (!progress(copyFraction) || !deleteAfter) {
    return;
  }

  auto checkRemote = [&] {
    if (!entry.MatchesDownload(session.Lstat(remoteFilename))) {
      throw Exception{"remote file changed, skipping deletion", false};
    }
  };
  checkRemote();
  if (!progress(copyFraction)) {
    return;
  }

  // SFTP v3 timestamps have only second precision. Reopen the path to catch a
  // same-size replacement that would pass both attribute checks.
  download.BeginVerification();
  uint64_t verified = 0;
  session.ReadFile(remoteFilename, [&](std::span<const char> data) {
    if (data.size() > size - verified) {
      throw Exception{"file contents differ, skipping deletion", false};
    }
    download.Verify(data);
    verified += data.size();
    if (!progress(0.5f + 0.5f * static_cast<float>(verified) / size)) {
      throw Exception{"download canceled", false};
    }
  });
  if (verified != size) {
    throw Exception{"file contents differ, skipping deletion", false};
  }

  // Keep the verified file open across the final network request so its ID
  // cannot be reused if another process removes it.
  checkRemote();
  if (!progress(1.0f)) {
    return;
  }
  download.FinishVerification();
  // Disconnect can arrive while checking or closing a file on a slow volume.
  if (progress(1.0f)) {
    session.Unlink(remoteFilename);
  }
}

}  // namespace sftp
