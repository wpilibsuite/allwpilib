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

#include <algorithm>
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
 * Copies the listed bytes of a log into a new local file. Automatic deletion
 * requires a complete read through EOF and a second pass to verify the saved
 * contents. A failed transfer discards the partial local file. A failed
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

  // A copy-only snapshot can stop at the listed size even if logging continues.
  // For deletion, read through EOF to detect growth even for an empty listing.
  uint64_t size = entry.attrs.filesize;
  float copyFraction = deleteAfter ? 0.5f : 1.0f;
  uint64_t total = 0;
  auto writeChunk = [&](std::span<const char> data) {
    if (data.size() > size - total) {
      throw Exception{"remote file grew during download", false};
    }
    if (write(fd, data.data(), data.size()) !=
        static_cast<int64_t>(data.size())) {
      throw Exception{"error writing local file", false};
    }
    total += data.size();
    if (!progress(copyFraction * static_cast<float>(total) / size)) {
      throw Exception{"download canceled", false};
    }
  };
  session.ReadFile(remoteFilename, writeChunk, deleteAfter ? UINT64_MAX : size);
  if (total != size) {
    throw Exception{"unexpected end of file", false};
  }
  if (close(std::exchange(fd, -1)) != 0) {
    throw Exception{"error closing local file", false};
  }
  cleanup.release();

  if (!progress(copyFraction) || !deleteAfter) {
    return;
  }

  auto checkRemote = [&](float fraction) {
    if (!entry.MatchesDownload(session.Lstat(remoteFilename))) {
      throw Exception{"remote file changed, skipping deletion", false};
    }
    return progress(fraction);
  };
  if (!checkRemote(copyFraction)) {
    return;
  }

  // SFTP v3 timestamps have only second precision. Reopen the path to catch a
  // same-size replacement that would pass both attribute checks.
  fs::ifstream local{localFilename, std::ios::binary};
  if (!local) {
    throw Exception{"could not reopen local file, skipping deletion", false};
  }
  std::string buffer;
  uint64_t verified = 0;
  session.ReadFile(remoteFilename, [&](std::span<const char> data) {
    buffer.resize(data.size());
    if (data.size() > size - verified ||
        !local.read(buffer.data(), static_cast<std::streamsize>(data.size())) ||
        !std::ranges::equal(data, buffer)) {
      throw Exception{"file contents differ, skipping deletion", false};
    }
    verified += data.size();
    if (!progress(0.5f + 0.5f * static_cast<float>(verified) / size)) {
      throw Exception{"download canceled", false};
    }
  });
  if (verified != size || local.peek() != std::char_traits<char>::eof() ||
      local.bad()) {
    throw Exception{"file contents differ, skipping deletion", false};
  }
  local.close();
  if (local.fail()) {
    throw Exception{"error closing local file, skipping deletion", false};
  }

  // Check the path again and poll for Disconnect after the final lstat.
  if (checkRemote(1.0f)) {
    session.Unlink(remoteFilename);
  }
}

}  // namespace sftp
