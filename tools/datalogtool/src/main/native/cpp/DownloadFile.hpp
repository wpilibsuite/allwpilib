// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include <stdint.h>

#include <span>
#include <string>
#include <system_error>
#include <utility>

#include "Sftp.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/function_ref.hpp"
#include "wpi/util/scope"

namespace sftp {

/**
 * Copies a listed log into a new local file and optionally deletes the remote
 * copy. A failed transfer discards the partial local file. A failed deletion
 * preserves the completed local file.
 *
 * @param session Connected SFTP session.
 * @param entry Remote directory entry selected for download.
 * @param remoteFilename Remote path to read.
 * @param localFilename Local path to create.
 * @param deleteAfter Whether to remove the remote file after a successful copy.
 * @param progress Reports the fraction copied and returns false to cancel.
 */
template <typename SessionT>
void DownloadFile(SessionT& session, const DirectoryEntry& entry,
                  const std::string& remoteFilename,
                  const fs::path& localFilename, bool deleteAfter,
                  wpi::util::function_ref<bool(float)> progress) {
  std::error_code ec;
  auto file =
      fs::OpenFileForWrite(localFilename, ec, fs::CD_CreateNew, fs::OF_None);
  if (ec) {
    throw Exception{ec.message(), false};
  }
  int fd = fs::FileToFd(file, ec, fs::OF_None);
  auto cleanup = wpi::util::scope_exit{[&] {
    if (fd != -1) {
      close(fd);
    }
    fs::remove(localFilename, ec);
  }};
  if (fd == -1 || ec) {
    throw Exception{ec.message(), false};
  }

  // Read through EOF even for an empty listing. A live log may have grown.
  uint64_t size = entry.attrs.filesize;
  uint64_t total = 0;
  session.ReadFile(remoteFilename, [&](std::span<const char> data) {
    if (data.size() > size - total) {
      throw Exception{"remote file grew during download", false};
    }
    if (write(fd, data.data(), data.size()) !=
        static_cast<int64_t>(data.size())) {
      throw Exception{"error writing local file", false};
    }
    total += data.size();
    if (!progress(static_cast<float>(total) / size)) {
      throw Exception{"download canceled", false};
    }
  });
  if (total != size) {
    throw Exception{"unexpected end of file", false};
  }
  if (close(std::exchange(fd, -1)) != 0) {
    throw Exception{"error closing local file", false};
  }
  cleanup.release();

  // Recheck the path after both files close, then poll for cancellation one
  // last time in case Disconnect arrived during close or lstat.
  if (deleteAfter && !entry.MatchesDownload(session.Lstat(remoteFilename))) {
    throw Exception{"remote file changed, skipping deletion", false};
  }
  if (progress(1.0f) && deleteAfter) {
    session.Unlink(remoteFilename);
  }
}

}  // namespace sftp
