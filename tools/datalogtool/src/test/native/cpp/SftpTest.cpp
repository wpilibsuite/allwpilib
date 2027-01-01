// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Sftp.hpp"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <stdint.h>

#include <chrono>
#include <functional>
#include <future>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

#include "DownloadFile.hpp"
#include "SftpConnection.hpp"
#include "wpi/net/MulticastResolverClient.hpp"
#include "wpi/net/uv/Handle.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Tcp.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/net/uv/util.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/scope"

namespace uv = wpi::net::uv;

TEST_CASE("SFTP uses team-filtered discovery alongside the fixed team address",
          "[datalogtool]") {
  sftp::detail::ServerTarget target{" 0294 "};
  CHECK(target.team == "294");
  CHECK(target.host == "10.2.94.2");
  CHECK_FALSE(target.IsLocal());
  CHECK_FALSE(target.MatchesHost("robot.local."));

  CHECK(sftp::detail::ServerTarget{"25599"}.host == "10.255.99.2");
  sftp::detail::ServerTarget large{"25600"};
  CHECK(large.host.empty());
  CHECK(large.team == "25600");
}

TEST_CASE("SFTP mDNS matches only the requested local hostname",
          "[datalogtool]") {
  sftp::detail::ServerTarget target{" robot.local "};
  CHECK(target.team.empty());
  CHECK(target.host == "robot.local");
  CHECK(target.IsLocal());
  CHECK(target.MatchesHost("RoBoT.Local."));
  CHECK(sftp::detail::ServerTarget{"ROBOT.LOCAL."}.MatchesHost("robot.local"));
  CHECK_FALSE(target.MatchesHost("other-robot.local."));
  CHECK_FALSE(target.MatchesHost("robot.local.example."));
  CHECK_FALSE(target.MatchesHost("robot"));
}

TEST_CASE("SFTP selects the requested robot and SSH port from discovery",
          "[datalogtool]") {
  using sftp::detail::GetServiceAddress;
  sftp::detail::ServerTarget team{"0294"};
  sftp::detail::ServerTarget host{"robot.local"};
  wpi::net::MulticastResolverClient::ServiceData service{
      0xc0a80102, 1740, "Systemcore-FIRST", "Robot.Local.", {{"team", "1234"}}};

  CHECK_FALSE(GetServiceAddress(team, service, 22));
  CHECK(GetServiceAddress(host, service, 22));
  service.txt.clear();
  CHECK_FALSE(GetServiceAddress(team, service, 22));
  CHECK(GetServiceAddress(host, service, 22));

  service.hostName = "other.local.";
  service.txt = {{"other", "value"}, {"team", " 294 "}};
  CHECK_FALSE(GetServiceAddress(host, service, 22));
  auto addr = GetServiceAddress(team, service, 2222);
  REQUIRE(addr);
  REQUIRE(addr->sin_family == AF_INET);
  std::string ip;
  unsigned int port = 0;
  REQUIRE(uv::AddrToName(*addr, &ip, &port) == 0);
  CHECK(ip == "192.168.1.2");
  CHECK(port == 2222);

  service.ipv4Address = 0;
  CHECK_FALSE(GetServiceAddress(team, service, 22));
}

TEST_CASE("SFTP keeps direct addresses and other hostnames out of discovery",
          "[datalogtool]") {
  for (auto host : {"10.2.94.2", "::1", "fe80::1%3", "localhost",
                    "robot.local.example", "notlocal"}) {
    sftp::detail::ServerTarget target{host};
    CHECK(target.host == host);
    CHECK(target.team.empty());
    CHECK_FALSE(target.IsLocal());
    CHECK_FALSE(target.MatchesHost(host));
  }
}

TEST_CASE("SFTP discovery and direct connections have independent timeouts",
          "[datalogtool]") {
  using namespace std::chrono_literals;
  auto loop = uv::Loop::Create();
  REQUIRE(loop);
  auto server = uv::Tcp::Create(loop);
  REQUIRE(server);
  auto cleanup = wpi::util::scope_exit{[&] {
    server->Close();
    loop->Run();
  }};
  server->Bind("127.0.0.1", 0);
  auto address = server->GetSock();
  REQUIRE(address.ss_family == AF_INET);
  addrinfo result{};
  result.ai_addr = reinterpret_cast<sockaddr*>(&address);

  sftp::detail::ConnectionAttempts attempts;
  int stops = 0;
  auto stopDiscovery = [&] { ++stops; };
  SECTION("a system lookup finishing after discovery can still connect") {
    server->Listen();
    SECTION("no matching announcements") {}
    SECTION("the same address was pending when discovery expired") {
      attempts.StartAttempt(*result.ai_addr);
    }
    bool resolvedAfterDiscovery = false;
    uv::Timer::SingleShot(attempts.loop, 1ms, [&] {
      resolvedAfterDiscovery = stops == 1;
      attempts.Resolved(result, 3s);
    });
    auto stream = attempts.Run(0ms, stopDiscovery);
    CHECK(resolvedAfterDiscovery);
    REQUIRE(stream);
    CHECK_FALSE(stream->IsClosing());
  }
  SECTION("discovery expiring leaves a pending direct connection open") {
    server->Listen();
    attempts.Resolved(result, 3s);
    auto stream = attempts.Run(0ms, stopDiscovery);
    REQUIRE(stream);
    CHECK_FALSE(stream->IsClosing());
  }
  SECTION("discovery expiring after a refused connection preserves the error") {
    server->Listen();
    attempts.Resolved(result, 3s);
    // macOS can time out on a bound, non-listening port. Inject the refusal
    // before the loop can dispatch the connection callback.
    attempts.loop->Walk([](uv::Handle& handle) {
      if (handle.GetType() == UV_TCP) {
        handle.ReportError(UV_ECONNREFUSED);
      }
    });
    REQUIRE(attempts.GetError().code() == UV_ECONNREFUSED);
    CHECK_FALSE(attempts.Run(0ms, stopDiscovery));
    CHECK(attempts.GetError().code() == UV_ECONNREFUSED);
  }
  SECTION("a discovered connection timeout takes precedence over a DNS error") {
    server->Listen();
    attempts.StartAttempt(*result.ai_addr);
    SECTION("DNS fails before the discovery deadline") {
      attempts.loop->ReportError(UV_EAI_NONAME);
    }
    SECTION("DNS fails after the discovery deadline") {
      uv::Timer::SingleShot(attempts.loop, 1ms,
                            [&] { attempts.loop->ReportError(UV_EAI_NONAME); });
    }
    // Expire discovery before the pending connection callback can run.
    CHECK_FALSE(attempts.Run(0ms, stopDiscovery));
    CHECK(attempts.GetError().code() == UV_ETIMEDOUT);
  }
  SECTION("a DNS error is preserved when discovery finds no addresses") {
    attempts.loop->ReportError(UV_EAI_NONAME);
    CHECK_FALSE(attempts.Run(0ms, stopDiscovery));
    CHECK(attempts.GetError().code() == UV_EAI_NONAME);
  }
  SECTION("discovery without any addresses times out") {
    CHECK_FALSE(attempts.Run(0ms, stopDiscovery));
    CHECK(attempts.GetError().code() == UV_ETIMEDOUT);
  }
  CHECK(stops == 1);
}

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
  std::function<void()> onCopyClose;
  std::function<void()> onFirstStat;
  std::function<void()> onFinalStat;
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
    if (reads == 1 && onCopyClose) {
      onCopyClose();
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
    if (stats == 1 && onFirstStat) {
      onFirstStat();
    }
    if (stats == 2 && onFinalStat) {
      onFinalStat();
    }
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
  auto checkNoTempFiles = [&] {
    for (auto&& file : fs::directory_iterator{dir}) {
      CHECK(file.path() == local);
    }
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

  SECTION("existing destination is never opened for writing") {
    fs::ofstream{local} << "existing";
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK(session.reads == 0);
    CHECK_FALSE(session.deleted);
    CHECK(readLocal() == "existing");
    checkNoTempFiles();
  }
  SECTION("a destination created during transfer belongs to someone else") {
    session.onCopyClose = [&] {
      CHECK_FALSE(fs::exists(local));
      fs::ofstream{local} << "other";
    };
    SECTION("publish collision") {
      deleteAfter = true;
    }
    SECTION("copy-only close failure") {
      deleteAfter = false;
      session.failOnClose = 1;
    }
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK(session.reads == 1);
    CHECK_FALSE(session.deleted);
    CHECK(readLocal() == "other");
    checkNoTempFiles();
  }
  SECTION("disconnect during the copy preserves a new destination") {
    CHECK_THROWS_AS(
        sftp::DownloadFile(session, listed, listed.name, local, true,
                           [&](float) {
                             fs::ofstream{local} << "other";
                             return false;
                           }),
        sftp::Exception);
    CHECK_FALSE(session.deleted);
    CHECK(readLocal() == "other");
    checkNoTempFiles();
  }
#ifndef _WIN32
  SECTION("verification rejects a replacement before the second remote read") {
    auto original = dir / "original";
    auto replacement = dir / "replacement";
    SECTION("FIFO with no writer") {
      REQUIRE(mkfifo(replacement.c_str(), 0600) == 0);
    }
    SECTION("symlink back to the downloaded file") {
      fs::create_symlink(original, replacement);
    }
    session.onFirstStat = [&] {
      fs::rename(local, original);
      fs::rename(replacement, local);
    };

    auto transfer = std::async(std::launch::async, download);
    if (transfer.wait_for(std::chrono::seconds{2}) !=
        std::future_status::ready) {
      // Unblock a regressed FIFO open before the future joins the worker.
      int fd = open(local.c_str(), O_WRONLY | O_NONBLOCK);
      if (fd != -1) {
        close(fd);
      }
      FAIL("Verification blocked while reopening the destination");
    }
    CHECK_THROWS_AS(transfer.get(), sftp::Exception);
    CHECK(session.reads == 1);
    CHECK_FALSE(session.deleted);
    CHECK(fs::file_size(original) == listed.attrs.filesize);
  }
#endif
  SECTION("disconnect after the final remote check cancels deletion") {
    bool disconnect = false;
    sftp::DownloadFile(session, listed, listed.name, local, true, [&](float) {
      if (disconnect) {
        return false;
      }
      // Request Disconnect just after the poll preceding local verification.
      disconnect = session.stats == 2;
      return true;
    });
    CHECK(disconnect);
    CHECK_FALSE(session.deleted);
    CHECK(readLocal() == "test");
  }
  SECTION("the verified destination must survive the final remote check") {
    SECTION("removed") {
      session.onFinalStat = [&] { REQUIRE(fs::remove(local)); };
      CHECK_THROWS_AS(download(), sftp::Exception);
      CHECK_FALSE(fs::exists(local));
    }
    SECTION("replaced with the same size and modification time") {
      session.onFinalStat = [&] {
        auto other = dir / "other";
        fs::ofstream{other} << "next";
        fs::last_write_time(other, fs::last_write_time(local));
        fs::rename(local, dir / "original");
        fs::rename(other, local);
        fs::remove(dir / "original");
      };
      CHECK_THROWS_AS(download(), sftp::Exception);
      CHECK(readLocal() == "next");
    }
    SECTION("truncated in place") {
      session.onFinalStat = [&] { fs::resize_file(local, 0); };
      CHECK_THROWS_AS(download(), sftp::Exception);
      CHECK(fs::file_size(local) == 0);
    }
    SECTION("modified in place without changing size") {
      session.onFinalStat = [&] {
        auto modified = fs::last_write_time(local) + std::chrono::seconds{10};
        fs::ofstream{local} << "next";
        fs::last_write_time(local, modified);
      };
      CHECK_THROWS_AS(download(), sftp::Exception);
      CHECK(readLocal() == "next");
    }
    CHECK(session.stats == 2);
    CHECK_FALSE(session.deleted);
    checkNoTempFiles();
  }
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
    checkNoTempFiles();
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
    checkNoTempFiles();
  }
  SECTION("remote close failed") {
    session.failOnClose = 1;
    CHECK_THROWS_AS(download(), sftp::Exception);
    CHECK_FALSE(session.deleted);
    CHECK(fs::is_empty(dir));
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
