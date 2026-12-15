// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "TimeSyncReceiver.hpp"

#include <chrono>

#include "wpi/nt/ntcore_cpp.hpp"

#ifdef __linux__
#include <sys/socket.h>
#endif

#if defined(__linux__) && defined(SO_TIMESTAMPNS_NEW)
#include <fcntl.h>
#include <linux/time_types.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>

#include "net/ReceiveClock.hpp"
#include "net/TimeSyncStructs.hpp"
#include "wpi/net/uv/Poll.hpp"
#include "wpi/util/timestamp.hpp"
#endif

using namespace std::chrono_literals;
using std::chrono::nanoseconds;
using namespace wpi::net;
using namespace wpi::tsp;

#if defined(__linux__) && defined(SO_TIMESTAMPNS_NEW)
namespace {
ReceiveClock::Reading ReadClocks() {
  auto read = [] {
    return ReceiveClock::Reading{
        nanoseconds{wpi::util::NowDefault()}, nanoseconds{wpi::nt::Now()},
        ReceiveClock::Realtime{nanoseconds{wpi::util::GetSystemTime()}},
        nanoseconds{wpi::util::NowDefault()}};
  };
  // A cold first call or preemption can take longer than the allowed skew.
  auto reading = read();
  return reading.IsTimely() ? reading : read();
}

nanoseconds ReceiveTime(msghdr& msg, ReceiveClock& clock) {
  auto reading = ReadClocks();
  if (msg.msg_flags & MSG_CTRUNC) {
    return reading.now;
  }
  for (auto* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
    if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SO_TIMESTAMPNS_NEW ||
        c->cmsg_len < CMSG_LEN(sizeof(__kernel_timespec))) {
      continue;
    }
    __kernel_timespec ts;
    std::memcpy(&ts, CMSG_DATA(c), sizeof(ts));
    std::chrono::seconds seconds{ts.tv_sec};
    nanoseconds fraction{ts.tv_nsec};
    if (seconds < 0s || fraction < 0ns || fraction >= 1s ||
        seconds > std::chrono::duration_cast<std::chrono::seconds>(
                      nanoseconds::max() - fraction)) {
      break;
    }
    return clock.Convert(ReceiveClock::Realtime{seconds + fraction}, reading);
  }
  return reading.now;
}

void Receive(int fd, ReceiveClock& clock,
             const TimeSyncReceiveCallback& callback) {
  // Bound each batch so a busy socket cannot starve timers or shutdown.
  for (int i = 0; i < 32; ++i) {
    std::array<uint8_t, wpi::util::Struct<TspPong>::GetSize()> data;
    constexpr size_t CONTROL_SIZE = CMSG_SPACE(sizeof(__kernel_timespec));
    alignas(cmsghdr) uint8_t control[CONTROL_SIZE];
    sockaddr_in sender{};
    iovec buf{data.data(), data.size()};
    msghdr msg{};
    msg.msg_name = &sender;
    msg.msg_namelen = sizeof(sender);
    msg.msg_iov = &buf;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);

    auto size = recvmsg(fd, &msg, MSG_DONTWAIT);
    if (size < 0) {
      if (errno == EINTR) {
        continue;
      }
      return;  // EAGAIN when the queue is drained
    }
    if (size == 0 || (msg.msg_flags & MSG_TRUNC) != 0) {
      continue;
    }
    auto received = ReceiveTime(msg, clock);
    callback(std::span{data}.first(size),
             reinterpret_cast<const sockaddr&>(sender), received);
  }
}

bool StartPoll(uv::Udp& udp, const TimeSyncReceiveCallback& callback) {
  uv_os_fd_t socket;
  if (uv_fileno(udp.GetRawHandle(), &socket) != 0) {
    return false;
  }
  // EventLoopRunner closes handles in creation order. Poll a duplicate so
  // closing the UDP handle cannot invalidate a still-active poll descriptor.
  int fd = fcntl(socket, F_DUPFD_CLOEXEC, 0);
  if (fd < 0) {
    return false;
  }
  int on = 1;
  if (setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS_NEW, &on, sizeof(on)) != 0) {
    close(fd);
    return false;
  }
  auto poll = uv::Poll::CreateSocket(udp.GetLoopRef(), fd);
  if (!poll) {
    close(fd);
    return false;
  }
  poll->closed.connect([fd] { close(fd); });
  poll->pollEvent.connect(
      [fd, callback, clock = ReceiveClock{ReadClocks()}](int events) mutable {
        if (events & UV_READABLE) {
          Receive(fd, clock, callback);
        }
      });
  poll->error.connect([fd, handle = poll.get(), &udp](uv::Error err) {
    // libuv stops polling on POLLERR, including ICMP port unreachable on a
    // connected client. Clear the pending datagram error and resume probing.
    int pending = 0;
    socklen_t len = sizeof(pending);
    if (err.code() == UV_EBADF &&
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &pending, &len) == 0 && pending) {
      handle->Start(UV_READABLE);
      return;
    }
    handle->Close();
    udp.StartRecv();
  });
  poll->Start(UV_READABLE);
  return true;
}
}  // namespace
#endif

void wpi::tsp::StartTimeSyncReceive(uv::Udp& udp,
                                    TimeSyncReceiveCallback callback) {
  udp.received.connect([callback](uv::Buffer& buf, size_t size,
                                  const sockaddr& sender, unsigned flags) {
    if (!(flags & UV_UDP_PARTIAL)) {
      callback(buf.bytes().first(size), sender, nanoseconds{wpi::nt::Now()});
    }
  });

#if defined(__linux__) && defined(SO_TIMESTAMPNS_NEW)
  if (StartPoll(udp, callback)) {
    return;
  }
#endif
  udp.StartRecv();
}
