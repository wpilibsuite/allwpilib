// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Sftp.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "wpi/net/MulticastResolverClient.hpp"
#include "wpi/net/SystemcoreResolverClient.hpp"
#include "wpi/net/uv/GetAddrInfo.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Tcp.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/net/uv/util.hpp"
#include "wpi/util/Logger.hpp"

using namespace sftp;
namespace uv = wpi::net::uv;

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

// Run a private loop only for connection setup and teardown. libssh2 owns
// all I/O on the connected socket until the SSH session has been freed.
struct Session::Connection {
  uv::Error error{UV_ETIMEDOUT};
  std::shared_ptr<uv::Loop> loop = uv::Loop::Create();
  std::shared_ptr<uv::Tcp> stream;

  ~Connection() {
    if (stream) {
      stream->Close();
      loop->Run();
    }
  }

  /**
   * Connects to the first reachable direct or discovered address.
   *
   * @param host Team number, server hostname, or address.
   * @param port SSH server port.
   * @param timeout Time limit for discovery and TCP connection attempts.
   * @return Connected socket, owned by this connection.
   */
  libssh2_socket_t Connect(const std::string& host, int port,
                           std::chrono::milliseconds timeout) {
    detail::ServerTarget target{host};
    if (!loop || (target.host.empty() && target.team.empty())) {
      throw Exception{"Cannot initialize the SSH connection"};
    }
    auto timer = uv::Timer::Create(loop);
    if (!timer) {
      throw Exception{"Cannot initialize the connection timer"};
    }
    loop->error.connect([this](uv::Error err) { error = err; });
    timer->timeout.connect([this] {
      error = uv::Error{UV_ETIMEDOUT};
      loop->Stop();
    });

    // Systemcore advertises its own service port. Always use the SSH port.
    wpi::util::Logger logger;
    std::shared_ptr<wpi::net::SystemcoreResolverClient> systemcore;
    std::vector<std::shared_ptr<wpi::net::MulticastResolverClient>> resolvers;
    if (!target.team.empty()) {
      systemcore = wpi::net::SystemcoreResolverClient::Create(
          *loop, logger, target.team, port);
      if (systemcore) {
        systemcore->serverResolved.connect([this](const auto& data) {
          sockaddr_in addr;
          if (uv::NameToAddr(data.host, data.port, &addr) == 0 &&
              addr.sin_addr.s_addr != 0) {
            StartAttempt(reinterpret_cast<const sockaddr&>(addr));
          }
        });
      }
    } else if (target.IsLocal()) {
      for (auto type : {"_Systemcore._tcp", "_ssh._tcp"}) {
        auto resolver =
            wpi::net::MulticastResolverClient::Create(*loop, logger, type);
        if (resolver) {
          resolver->serviceResolved.connect(
              [this, &target, port](const auto& data) {
                if (data.ipv4Address && target.MatchesHost(data.hostName)) {
                  sockaddr_in addr{};
                  addr.sin_family = AF_INET;
                  addr.sin_port = htons(static_cast<uint16_t>(port));
                  addr.sin_addr.s_addr = htonl(data.ipv4Address);
                  StartAttempt(reinterpret_cast<const sockaddr&>(addr));
                }
              });
          resolvers.emplace_back(std::move(resolver));
        }
      }
    }

    if (systemcore || !resolvers.empty()) {
      // Discovery may still succeed after all direct attempts have failed.
      timer->Start(timeout);
    } else {
      timer->Unreference();
    }
    if (!target.host.empty()) {
      addrinfo hints{};
      hints.ai_family = AF_UNSPEC;
      hints.ai_socktype = SOCK_STREAM;
      uv::GetAddrInfo(
          loop,
          [this, timer, timeout](const addrinfo& addresses) {
            if (loop->IsClosing()) {
              return;
            }
            if (!timer->IsActive()) {
              timer->Start(timeout);
            }
            for (auto addr = &addresses; addr; addr = addr->ai_next) {
              StartAttempt(*addr->ai_addr);
            }
          },
          target.host, std::to_string(port), hints);
    }
    loop->Run();

    // Ignore late DNS results and stop discovery before closing its handles.
    loop->SetClosing();
    if (systemcore) {
      systemcore->Close();
    }
    for (auto&& resolver : resolvers) {
      resolver->Close();
    }
    loop->Walk([&](uv::Handle& handle) {
      if (&handle != stream.get()) {
        handle.Close();
      }
    });
    // An in-flight OS lookup can't always be canceled. If mDNS won, start
    // SSH immediately and drain any remaining lookup during teardown.
    loop->Run(stream ? uv::Loop::Mode::NO_WAIT : uv::Loop::Mode::DEFAULT);
    if (!stream) {
      throw Exception{std::format("Could not connect to {} port {}: {}", host,
                                  port, error.str())};
    }
    uv_os_fd_t fd;
    if (int rc = uv_fileno(stream->GetRawHandle(), &fd); rc < 0) {
      throw Exception{uv_strerror(rc)};
    }
#ifdef _WIN32
    return reinterpret_cast<libssh2_socket_t>(fd);
#else
    return fd;
#endif
  }

 private:
  void StartAttempt(const sockaddr& address) {
    // DNS, fixed addresses and repeated announcements can overlap.
    if (address.sa_family == AF_INET) {
      auto ip = reinterpret_cast<const sockaddr_in&>(address).sin_addr.s_addr;
      if (!m_attempted.insert(ip).second) {
        return;
      }
    }
    if (auto tcp = uv::Tcp::Create(loop)) {
      tcp->error.connect([this](uv::Error err) {
        if (err.code() != UV_ECANCELED) {
          error = err;
        }
      });
      tcp->Connect(address, [this, tcp] {
        if (!stream && !tcp->IsClosing()) {
          stream = tcp;
          loop->Stop();
        }
      });
    }
  }

  std::unordered_set<uint32_t> m_attempted;
};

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
  constexpr std::chrono::milliseconds TIMEOUT{3000};
  m_connection = std::make_unique<Connection>();
  auto socket = m_connection->Connect(host, port, TIMEOUT);

  m_session.reset(libssh2_session_init());
  if (!m_session) {
    throw Exception{"The SSH session could not be allocated."};
  }
  libssh2_session_set_timeout(m_session.get(), TIMEOUT.count());
  if (libssh2_session_handshake(m_session.get(), socket) != 0) {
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
      if (libssh2_sftp_close_handle(dir.release()) != 0) {
        ThrowError();
      }
      return entries;
    }
    entries.emplace_back(std::string{name, static_cast<size_t>(len)}, attrs);
  }
}

void Session::ReadFile(
    const std::string& filename,
    wpi::util::function_ref<void(std::span<const char>)> onData,
    uint64_t maxBytes) {
  Handle file{libssh2_sftp_open(m_sftp, filename.c_str(), LIBSSH2_FXF_READ, 0),
              libssh2_sftp_close_handle};
  if (!file) {
    ThrowError();
  }

  char buf[32 * 1024];
  while (maxBytes != 0) {
    auto len = static_cast<size_t>(std::min<uint64_t>(maxBytes, sizeof(buf)));
    auto count = libssh2_sftp_read(file.get(), buf, len);
    if (count < 0) {
      ThrowError();
    }
    if (count == 0) {
      break;
    }
    onData({buf, static_cast<size_t>(count)});
    maxBytes -= count;
  }
  if (libssh2_sftp_close_handle(file.release()) != 0) {
    ThrowError();
  }
}

DirectoryEntry Session::Lstat(const std::string& filename) {
  DirectoryEntry entry{filename};
  if (libssh2_sftp_lstat(m_sftp, filename.c_str(), &entry.attrs) != 0) {
    ThrowError();
  }
  return entry;
}

void Session::Unlink(const std::string& filename) {
  if (libssh2_sftp_unlink(m_sftp, filename.c_str()) < 0) {
    ThrowError();
  }
}
