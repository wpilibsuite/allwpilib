// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "DownloadFile.hpp"

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>

#include <algorithm>
#include <span>
#include <string>
#include <system_error>
#include <utility>

#include <uv.h>

#include "Sftp.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/scope"

using namespace sftp;
using namespace sftp::detail;

namespace {

int OpenForVerification(const fs::path& path) {
#ifdef _WIN32
  auto file = CreateFileW(
      path.c_str(), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return -1;
  }
  std::error_code ec;
  return fs::FileToFd(file, ec, fs::OF_None);
#else
  // A replacement FIFO would block a normal open before we could check its ID.
  uv_fs_t req;
  int fd = uv_fs_open(
      nullptr, &req, path.c_str(),
      UV_FS_O_RDONLY | UV_FS_O_NONBLOCK | UV_FS_O_NOFOLLOW | UV_FS_O_NOCTTY, 0,
      nullptr);
  uv_fs_req_cleanup(&req);
  return fd;
#endif
}

// Use libuv's file IDs on all platforms. The Windows CRT reports zero for
// st_ino, which cannot distinguish a replacement with identical metadata.
bool StatFile(int fd, uv_stat_t& result) {
  uv_fs_t req;
  auto cleanup = wpi::util::scope_exit{[&] { uv_fs_req_cleanup(&req); }};
  if (uv_fs_fstat(nullptr, &req, fd, nullptr) < 0) {
    return false;
  }
  result = req.statbuf;
  return true;
}

bool IsRegularFile(const uv_stat_t& stat) {
#ifdef _WIN32
  return (stat.st_mode & _S_IFMT) == _S_IFREG;
#else
  return S_ISREG(stat.st_mode);
#endif
}

bool StatPath(const fs::path& path, uv_stat_t& result) {
#ifdef _WIN32
  // libuv's Windows path and handle queries can report different widths for
  // the volume serial number. Compare file IDs from handles on both sides.
  int fd = OpenForVerification(path);
  if (fd < 0) {
    return false;
  }
  bool ok = StatFile(fd, result);
  return close(fd) == 0 && ok;
#else
  uv_fs_t req;
  auto cleanup = wpi::util::scope_exit{[&] { uv_fs_req_cleanup(&req); }};
  if (uv_fs_lstat(nullptr, &req, path.c_str(), nullptr) < 0) {
    return false;
  }
  result = req.statbuf;
  return true;
#endif
}

// std::filesystem::rename can overwrite a file created during the transfer.
void PublishNew(const fs::path& from, const fs::path& to) {
#ifdef _WIN32
  if (!MoveFileW(from.c_str(), to.c_str())) {
    throw Exception{std::system_category().message(GetLastError()), false};
  }
#elif defined(__APPLE__)
  if (renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) != 0) {
    throw Exception{std::generic_category().message(errno), false};
  }
#elif defined(__linux__)
  if (renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(),
                RENAME_NOREPLACE) != 0) {
    throw Exception{std::generic_category().message(errno), false};
  }
#else
  std::error_code ec;
  fs::create_hard_link(from, to, ec);
  if (ec) {
    throw Exception{ec.message(), false};
  }
  fs::remove(from, ec);
#endif
}

}  // namespace

LocalDownload::LocalDownload(const fs::path& destination)
    : m_destination{destination} {
  std::error_code ec;
  if (fs::exists(fs::symlink_status(destination, ec))) {
    throw Exception{std::make_error_code(std::errc::file_exists).message(),
                    false};
  }

  auto pattern = (destination.parent_path() / ".datalogtool-XXXXXX").u8string();
  uv_fs_t temp;
  auto cleanup = wpi::util::scope_exit{[&] { uv_fs_req_cleanup(&temp); }};
  m_fd = uv_fs_mkstemp(nullptr, &temp,
                       reinterpret_cast<const char*>(pattern.c_str()), nullptr);
  if (m_fd < 0) {
    throw Exception{uv_strerror(m_fd), false};
  }
  m_temp = std::u8string{temp.path, temp.path + pattern.size()};
  uv_stat_t created;
  if (!StatFile(m_fd, created)) {
    close(m_fd);
    fs::remove(m_temp, ec);
    throw Exception{"could not identify temporary file", false};
  }
  m_device = created.st_dev;
  m_inode = created.st_ino;
}

LocalDownload::~LocalDownload() {
  if (m_fd != -1) {
    close(m_fd);
  }
  uv_stat_t current;
  if (!m_temp.empty() && StatPath(m_temp, current) &&
      current.st_dev == m_device && current.st_ino == m_inode) {
    std::error_code ec;
    fs::remove(m_temp, ec);
  }
}

void LocalDownload::Write(std::span<const char> data) {
  if (write(m_fd, data.data(), data.size()) !=
      static_cast<int64_t>(data.size())) {
    throw Exception{"error writing local file", false};
  }
  m_size += data.size();
}

void LocalDownload::Publish() {
  if (close(std::exchange(m_fd, -1)) != 0) {
    throw Exception{"error closing local file", false};
  }
  uv_stat_t saved;
  if (!StatPath(m_temp, saved) || saved.st_dev != m_device ||
      saved.st_ino != m_inode || saved.st_size != m_size) {
    throw Exception{"temporary file changed during download", false};
  }
  m_mtimeSeconds = saved.st_mtim.tv_sec;
  m_mtimeNanoseconds = saved.st_mtim.tv_nsec;
  PublishNew(m_temp, m_destination);
  m_temp.clear();
}

void LocalDownload::BeginVerification() {
  if (m_inode == 0) {
    throw Exception{"local file ID unavailable, skipping deletion", false};
  }
  int fd = OpenForVerification(m_destination);
  if (fd < 0) {
    throw Exception{"could not reopen local file, skipping deletion", false};
  }
  m_fd = fd;
  uv_stat_t opened;
  if (!StatFile(m_fd, opened) || !IsRegularFile(opened) ||
      opened.st_dev != m_device || opened.st_ino != m_inode) {
    throw Exception{"local file changed, skipping deletion", false};
  }
}

void LocalDownload::Verify(std::span<const char> data) {
  m_buffer.resize(data.size());
  if (read(m_fd, m_buffer.data(), m_buffer.size()) !=
          static_cast<int64_t>(data.size()) ||
      !std::ranges::equal(data, m_buffer)) {
    throw Exception{"file contents differ, skipping deletion", false};
  }
}

void LocalDownload::FinishVerification() {
  uv_stat_t current;
  if (!StatPath(m_destination, current) || current.st_dev != m_device ||
      current.st_ino != m_inode || current.st_size != m_size ||
      current.st_mtim.tv_sec != m_mtimeSeconds ||
      current.st_mtim.tv_nsec != m_mtimeNanoseconds) {
    throw Exception{"local file changed, skipping deletion", false};
  }
  if (close(std::exchange(m_fd, -1)) != 0) {
    throw Exception{"error closing local file, skipping deletion", false};
  }
}
