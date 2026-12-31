// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Sftp.hpp"

#include <chrono>
#include <span>
#include <string>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

#include "DownloadFile.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/scope"

TEST_CASE("SFTP identifies directories by their permission bits",
          "[datalogtool]") {
  sftp::DirectoryEntry entry;
  entry.attrs.permissions = LIBSSH2_SFTP_S_IFDIR | 0755;
  CHECK_FALSE(entry.IsDirectory());

  entry.attrs.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS | LIBSSH2_SFTP_ATTR_SIZE;
  CHECK(entry.IsDirectory());
  CHECK_FALSE(entry.IsRegularFileWithSize());
}

TEST_CASE("SFTP requires a regular file and a reported size for downloads",
          "[datalogtool]") {
  sftp::DirectoryEntry entry;
  entry.attrs.permissions = LIBSSH2_SFTP_S_IFREG | 0644;
  entry.attrs.flags = LIBSSH2_SFTP_ATTR_SIZE;
  CHECK_FALSE(entry.IsRegularFileWithSize());
  entry.attrs.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS;
  CHECK_FALSE(entry.IsRegularFileWithSize());

  entry.attrs.flags |= LIBSSH2_SFTP_ATTR_SIZE;
  entry.attrs.filesize = 0;
  CHECK(entry.IsRegularFileWithSize());
  CHECK_FALSE(entry.IsDirectory());

  entry.attrs.permissions = LIBSSH2_SFTP_S_IFLNK | 0777;
  CHECK_FALSE(entry.IsRegularFileWithSize());
}

namespace {
struct TestSession {
  sftp::DirectoryEntry current;
  std::string data = "test";
  bool closeFailed = false;
  bool cancelOnClose = false;
  bool cancelOnStat = false;
  bool canceled = false;
  bool deleted = false;

  void ReadFile(const std::string&,
                wpi::util::function_ref<void(std::span<const char>)> onData) {
    if (!data.empty()) {
      onData(data);
    }
    if (closeFailed) {
      throw sftp::Exception{"close failed", false};
    }
    canceled = cancelOnClose;
  }

  sftp::DirectoryEntry Lstat(const std::string&) {
    canceled |= cancelOnStat;
    return current;
  }

  void Unlink(const std::string&) { deleted = true; }
};
}  // namespace

TEST_CASE("SFTP only deletes a completed and unchanged download",
          "[datalogtool]") {
  auto dir = fs::temp_directory_path() /
             ("SftpTest_" +
              std::to_string(
                  std::chrono::steady_clock::now().time_since_epoch().count()));
  REQUIRE(fs::create_directory(dir));
  auto cleanup = wpi::util::scope_exit{[&] {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }};
  TestSession session;
  sftp::DirectoryEntry listed{"log.wpilog"};
  listed.attrs.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS | LIBSSH2_SFTP_ATTR_SIZE |
                       LIBSSH2_SFTP_ATTR_ACMODTIME;
  listed.attrs.permissions = LIBSSH2_SFTP_S_IFREG | 0644;
  listed.attrs.filesize = session.data.size();
  listed.attrs.mtime = 123;
  session.current = listed;
  auto local = dir / listed.name;
  auto download = [&] {
    sftp::DownloadFile(session, listed, listed.name, local, true,
                       [&](float) { return !session.canceled; });
  };

  SECTION("unchanged") {
    download();
    CHECK(session.deleted);
    CHECK(fs::file_size(local) == listed.attrs.filesize);
  }
  SECTION("remote close failed") {
    session.closeFailed = true;
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK_FALSE(session.deleted);
    CHECK_FALSE(fs::exists(local));
  }
  SECTION("changed size during transfer") {
    SECTION("short read") {
      session.data.pop_back();
    }
    SECTION("grew") {
      session.data += " more";
    }
    SECTION("started empty") {
      listed.attrs.filesize = 0;
    }
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK_FALSE(session.deleted);
    CHECK_FALSE(fs::exists(local));
  }
  SECTION("changed after transfer") {
    SECTION("grew") {
      ++session.current.attrs.filesize;
    }
    SECTION("modified in place") {
      ++session.current.attrs.mtime;
    }
    SECTION("replaced with symlink") {
      session.current.attrs.permissions = LIBSSH2_SFTP_S_IFLNK | 0777;
    }
    SECTION("missing attributes") {
      session.current.attrs.flags &= ~LIBSSH2_SFTP_ATTR_SIZE;
    }
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK_FALSE(session.deleted);
    CHECK(fs::file_size(local) == listed.attrs.filesize);
  }
  SECTION("disconnect during close or final attribute check") {
    SECTION("close") {
      session.cancelOnClose = true;
    }
    SECTION("empty file close") {
      session.data.clear();
      listed.attrs.filesize = 0;
      session.current = listed;
      session.cancelOnClose = true;
    }
    SECTION("lstat") {
      session.cancelOnStat = true;
    }
    download();
    CHECK_FALSE(session.deleted);
    CHECK(fs::file_size(local) == listed.attrs.filesize);
  }
}
