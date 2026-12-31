// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Sftp.hpp"

#include <stdint.h>

#include <chrono>
#include <iterator>
#include <optional>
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
  std::optional<std::string> replacement;
  int reads = 0;
  int stats = 0;
  int failOnClose = 0;
  int cancelOnClose = 0;
  int cancelOnStat = 0;
  bool canceled = false;
  bool deleted = false;

  void ReadFile(const std::string&,
                wpi::util::function_ref<void(std::span<const char>)> onData,
                uint64_t maxBytes = UINT64_MAX) {
    ++reads;
    auto bytes = std::span<const char>{data};
    if (bytes.size() > maxBytes) {
      bytes = bytes.first(static_cast<size_t>(maxBytes));
    }
    // Verification need not return the same chunk boundaries as the copy.
    if (reads == 2 && bytes.size() > 1) {
      onData(bytes.first(1));
      bytes = bytes.subspan(1);
    }
    if (!bytes.empty()) {
      onData(bytes);
    }
    if (reads == failOnClose) {
      throw sftp::Exception{"close failed", false};
    }
    canceled |= reads == cancelOnClose;
    if (reads == 1 && replacement) {
      data = *replacement;
    }
  }

  sftp::DirectoryEntry Lstat(const std::string&) {
    ++stats;
    canceled |= stats == cancelOnStat;
    return current;
  }

  void Unlink(const std::string&) { deleted = true; }
};
}  // namespace

TEST_CASE("SFTP snapshots and automatic deletion", "[datalogtool]") {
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
  auto readLocal = [&] {
    fs::ifstream file{local, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{file}, {}};
  };
  bool deleteAfter = true;
  float progress = 0;
  auto download = [&] {
    sftp::DownloadFile(session, listed, listed.name, local, deleteAfter,
                       [&](float fraction) {
                         progress = fraction;
                         return !session.canceled;
                       });
  };

  SECTION("copy only stops at the listed size") {
    deleteAfter = false;
    SECTION("log grew") {
      session.data += " more";
      download();
      CHECK(readLocal() == "test");
    }
    SECTION("empty log grew") {
      listed.attrs.filesize = 0;
      download();
      CHECK(fs::file_size(local) == 0);
    }
    CHECK(progress == 1.0f);
    CHECK(session.reads == 1);
    CHECK(session.stats == 0);
    CHECK_FALSE(session.deleted);
  }
  SECTION("copy only rejects a short read") {
    deleteAfter = false;
    session.data.pop_back();
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK_FALSE(fs::exists(local));
    CHECK_FALSE(session.deleted);
  }
  SECTION("unchanged") {
    SECTION("binary data") {
      session.data[1] = '\0';
    }
    SECTION("empty file") {
      session.data.clear();
      listed.attrs.filesize = 0;
      session.current = listed;
    }
    download();
    CHECK(session.reads == 2);
    CHECK(session.stats == 2);
    CHECK(progress == 1.0f);
    CHECK(session.deleted);
    CHECK(fs::file_size(local) == listed.attrs.filesize);
    CHECK(readLocal() == session.data);
  }
  SECTION("remote close failed") {
    session.failOnClose = 1;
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
    CHECK(session.reads == 1);
    CHECK_FALSE(session.deleted);
    CHECK(fs::file_size(local) == listed.attrs.filesize);
  }
  SECTION("verification fails with unchanged attributes") {
    SECTION("same size and modification time") {
      session.replacement = "tent";
    }
    SECTION("same size without a modification time") {
      listed.attrs.flags &= ~LIBSSH2_SFTP_ATTR_ACMODTIME;
      session.current = listed;
      session.replacement = "tent";
    }
    SECTION("short read") {
      session.replacement = "tes";
    }
    SECTION("extra data") {
      session.replacement = "test more";
    }
    SECTION("verification close failed") {
      session.failOnClose = 2;
    }
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK(session.reads == 2);
    CHECK_FALSE(session.deleted);
    CHECK(readLocal() == "test");
  }
  SECTION("disconnect during close or final attribute check") {
    SECTION("close") {
      session.cancelOnClose = 1;
    }
    SECTION("empty file close") {
      session.data.clear();
      listed.attrs.filesize = 0;
      session.current = listed;
      session.cancelOnClose = 1;
    }
    SECTION("lstat") {
      session.cancelOnStat = 1;
    }
    SECTION("verification close") {
      session.cancelOnClose = 2;
    }
    SECTION("final lstat") {
      session.cancelOnStat = 2;
    }
    download();
    CHECK_FALSE(session.deleted);
    CHECK(fs::file_size(local) == listed.attrs.filesize);
  }
}
