// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <libssh2.h>
#include <libssh2_sftp.h>

#include "wpi/util/function_ref.hpp"

namespace sftp {

/** A directory entry returned by the SFTP server. */
struct DirectoryEntry {
  std::string name;
  LIBSSH2_SFTP_ATTRIBUTES attrs{};

  /** Returns whether the server identified this entry as a directory. */
  bool IsDirectory() const {
    return (attrs.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) &&
           LIBSSH2_SFTP_S_ISDIR(attrs.permissions);
  }

  /** Returns whether this entry is a regular file with a known size. */
  bool IsRegularFileWithSize() const {
    return (attrs.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) &&
           LIBSSH2_SFTP_S_ISREG(attrs.permissions) &&
           (attrs.flags & LIBSSH2_SFTP_ATTR_SIZE);
  }

  /**
   * Checks the remote path again before deleting a downloaded log.
   *
   * @param current Entry returned by lstat after the download.
   * @return True if the file is still regular and its size and any previously
   *     reported modification time match the listing.
   */
  bool MatchesDownload(const DirectoryEntry& current) const {
    return current.IsRegularFileWithSize() &&
           current.attrs.filesize == attrs.filesize &&
           (!(attrs.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) ||
            ((current.attrs.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) &&
             current.attrs.mtime == attrs.mtime));
  }
};

/** An SSH connection or file transfer error. */
class Exception : public std::runtime_error {
 public:
  /**
   * Constructs an error.
   *
   * @param msg Error message.
   * @param fatal Whether the session must be discarded.
   */
  explicit Exception(const std::string& msg, bool fatal = true)
      : std::runtime_error{msg}, fatal{fatal} {}

  bool fatal;
};

/** A blocking SFTP connection for downloading logs. */
class Session {
 public:
  /**
   * Connects to the server, authenticates, and starts SFTP.
   *
   * @param host Server hostname or address.
   * @param port SSH server port.
   * @param user Username.
   * @param pass Password.
   */
  Session(const std::string& host, int port, const std::string& user,
          const std::string& pass);

  /** Closes the SFTP session and disconnects from the server. */
  ~Session();

  /**
   * Reads a remote directory.
   *
   * @param path Remote path.
   * @return Directory entries.
   */
  std::vector<DirectoryEntry> ReadDir(const std::string& path);

  /**
   * Reads a log up to a byte limit or EOF and checks for a successful close.
   *
   * @param filename Remote filename.
   * @param onData Called with each chunk before the buffer is reused.
   * @param maxBytes Maximum bytes to read. Defaults to reading through EOF.
   */
  void ReadFile(const std::string& filename,
                wpi::util::function_ref<void(std::span<const char>)> onData,
                uint64_t maxBytes = UINT64_MAX);

  /**
   * Gets the current attributes of a remote path without following symlinks.
   *
   * @param filename Remote filename.
   * @return The path and its attributes.
   */
  DirectoryEntry Lstat(const std::string& filename);

  /**
   * Deletes a remote file.
   *
   * @param filename Remote filename.
   */
  void Unlink(const std::string& filename);

 private:
  [[noreturn]]
  void ThrowError() const;

  struct Connection;
  std::unique_ptr<Connection> m_connection;
  std::unique_ptr<LIBSSH2_SESSION, decltype(&libssh2_session_free)> m_session{
      nullptr, libssh2_session_free};
  LIBSSH2_SFTP* m_sftp = nullptr;
};

}  // namespace sftp
