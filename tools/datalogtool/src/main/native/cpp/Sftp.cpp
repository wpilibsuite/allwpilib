// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Sftp.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "wpi/net/TCPConnector.h"
#include "wpi/util/Logger.hpp"

using namespace sftp;

namespace {
using Handle =
    std::unique_ptr<LIBSSH2_SFTP_HANDLE, decltype(&libssh2_sftp_close_handle)>;

std::string GetError(uint64_t status) {
  switch (status) {
    case LIBSSH2_FX_EOF:
      return "end of file";
    case LIBSSH2_FX_NO_SUCH_FILE:
      return "no such file";
    case LIBSSH2_FX_PERMISSION_DENIED:
      return "permission denied";
    case LIBSSH2_FX_FAILURE:
      return "SFTP failure";
    case LIBSSH2_FX_BAD_MESSAGE:
      return "SFTP bad message";
    case LIBSSH2_FX_NO_CONNECTION:
      return "SFTP no connection";
    case LIBSSH2_FX_CONNECTION_LOST:
      return "SFTP connection lost";
    case LIBSSH2_FX_OP_UNSUPPORTED:
      return "SFTP operation unsupported";
    case LIBSSH2_FX_INVALID_HANDLE:
      return "SFTP invalid handle";
    case LIBSSH2_FX_NO_SUCH_PATH:
      return "no such path";
    case LIBSSH2_FX_FILE_ALREADY_EXISTS:
      return "file already exists";
    case LIBSSH2_FX_WRITE_PROTECT:
      return "write protected filesystem";
    case LIBSSH2_FX_NO_MEDIA:
      return "no media inserted";
    case LIBSSH2_FX_NO_SPACE_ON_FILESYSTEM:
      return "no space left on the remote filesystem";
    case LIBSSH2_FX_QUOTA_EXCEEDED:
      return "remote storage quota exceeded";
    case LIBSSH2_FX_UNKNOWN_PRINCIPAL:
      return "unknown user or group";
    case LIBSSH2_FX_LOCK_CONFLICT:
      return "file lock conflict";
    case LIBSSH2_FX_DIR_NOT_EMPTY:
      return "directory is not empty";
    case LIBSSH2_FX_NOT_A_DIRECTORY:
      return "path is not a directory";
    case LIBSSH2_FX_INVALID_FILENAME:
      return "invalid filename";
    case LIBSSH2_FX_LINK_LOOP:
      return "symbolic link loop detected";
    default:
      return std::format("SFTP error {}", status);
  }
}
}  // namespace

void Session::ThrowError() const {
  char* msg = nullptr;
  int rc = libssh2_session_last_error(m_session.get(), &msg, nullptr, 0);
  // The SFTP status is only valid for a protocol error.
  if (rc == LIBSSH2_ERROR_SFTP_PROTOCOL && m_sftp) {
    auto status = libssh2_sftp_last_error(m_sftp);
    if (status != LIBSSH2_FX_OK) {
      bool fatal = status == LIBSSH2_FX_NO_CONNECTION ||
                   status == LIBSSH2_FX_CONNECTION_LOST;
      throw Exception{GetError(status), fatal};
    }
  }
  throw Exception{msg && *msg ? msg : std::format("SSH error {}", rc)};
}

Session::Session(const std::string& host, int port, const std::string& user,
                 const std::string& pass) {
  constexpr int TIMEOUT_SECONDS = 3;
  std::string error;
  wpi::util::Logger logger{[&](unsigned int, const char*, unsigned int,
                               const char* msg) { error = msg; }};
  m_stream = wpi::net::TCPConnector::connect(host.c_str(), port, logger,
                                             TIMEOUT_SECONDS);
  if (!m_stream) {
    throw Exception{error};
  }

  m_session.reset(libssh2_session_init());
  if (!m_session) {
    throw Exception{"The SSH session could not be allocated."};
  }
  libssh2_session_set_timeout(m_session.get(), TIMEOUT_SECONDS * 1000);
  if (libssh2_session_handshake(m_session.get(), m_stream->getNativeHandle()) !=
      0) {
    ThrowError();
  }
  if (libssh2_userauth_password(m_session.get(), user.c_str(), pass.c_str()) !=
      0) {
    ThrowError();
  }
  m_sftp = libssh2_sftp_init(m_session.get());
  if (!m_sftp) {
    ThrowError();
  }
}

Session::~Session() {
  libssh2_sftp_shutdown(m_sftp);
  libssh2_session_disconnect(m_session.get(), "Disconnecting");
}

std::vector<DirectoryEntry> Session::ReadDir(const std::string& path) {
  Handle dir{libssh2_sftp_opendir(m_sftp, path.c_str()),
             libssh2_sftp_close_handle};
  if (!dir) {
    ThrowError();
  }

  std::vector<DirectoryEntry> entries;
  char name[4096];
  while (true) {
    LIBSSH2_SFTP_ATTRIBUTES attrs{};
    int len = libssh2_sftp_readdir(dir.get(), name, sizeof(name), &attrs);
    if (len < 0) {
      ThrowError();
    }
    if (len == 0) {
      return entries;
    }
    entries.emplace_back(std::string{name, static_cast<size_t>(len)}, attrs);
  }
}

void Session::ReadFile(
    const std::string& filename, uint64_t size,
    wpi::util::function_ref<void(std::span<const char>)> onData) {
  Handle file{libssh2_sftp_open(m_sftp, filename.c_str(), LIBSSH2_FXF_READ, 0),
              libssh2_sftp_close_handle};
  if (!file) {
    ThrowError();
  }

  char buf[32 * 1024];
  while (size > 0) {
    auto count = libssh2_sftp_read(file.get(), buf,
                                   (std::min<uint64_t>)(size, sizeof(buf)));
    if (count < 0) {
      ThrowError();
    }
    if (count == 0) {
      throw Exception{"unexpected end of file", false};
    }
    onData({buf, static_cast<size_t>(count)});
    size -= count;
  }
}

void Session::Unlink(const std::string& filename) {
  if (libssh2_sftp_unlink(m_sftp, filename.c_str()) < 0) {
    ThrowError();
  }
}
