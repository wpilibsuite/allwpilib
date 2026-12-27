// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#ifdef __FIRST_SYSTEMCORE__

#include "wpi/hal/SerialPort.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <latch>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>

#include <asm/termbits.h>
#include <catch2/catch_test_macros.hpp>
#include <pthread.h>

#include "wpi/hal/Errors.h"
#include "wpi/util/Handle.hpp"
#include "wpi/util/scope"

namespace {

using Fd = wpi::util::Handle<int, close, -1>;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

termios2 GetSettings(int fd) {
  termios2 settings{};
  REQUIRE(ioctl(fd, TCGETS2, &settings) == 0);
  return settings;
}

class SerialPty {
 protected:
  SerialPty() {
    REQUIRE(m_master >= 0);
    REQUIRE(grantpt(m_master) == 0);
    REQUIRE(unlockpt(m_master) == 0);
    REQUIRE(ptsname_r(m_master, m_slaveName.data(), m_slaveName.size()) == 0);
  }

  void OpenSerial() {
    int32_t status = 0;
    m_serial = HAL_InitializeSerialPort(m_slaveName.data(), &status);
    REQUIRE(status == 0);
    REQUIRE(m_serial != HAL_INVALID_HANDLE);
  }

  termios2 GetSerialSettings() {
    int32_t status = 0;
    int fd = HAL_GetSerialFD(m_serial, &status);
    REQUIRE(status == 0);
    return GetSettings(fd);
  }

  void Write(std::string_view data) {
    int32_t status = 0;
    auto size = static_cast<int32_t>(data.size());
    REQUIRE(HAL_WriteSerial(m_serial, data.data(), size, &status) == size);
    REQUIRE(status == 0);
  }

  void QueueInput(std::string_view data) {
    REQUIRE(write(m_master, data.data(), data.size()) ==
            static_cast<ssize_t>(data.size()));
  }

  void CheckNoOutput() {
    pollfd descriptor{m_master, POLLIN, 0};
    CHECK(poll(&descriptor, 1, 10) == 0);
  }

  void CheckOutput(std::string_view expected) {
    std::string actual(expected.size(), '\0');
    size_t total = 0;
    while (total < actual.size()) {
      pollfd descriptor{m_master, POLLIN, 0};
      REQUIRE(poll(&descriptor, 1, 1000) == 1);
      auto count = read(m_master, actual.data() + total, actual.size() - total);
      REQUIRE(count > 0);
      total += static_cast<size_t>(count);
    }
    CHECK(actual == expected);
    CheckNoOutput();
  }

  Fd m_master{posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC)};
  std::array<char, 64> m_slaveName{};
  wpi::util::Handle<HAL_SerialPortHandle, HAL_CloseSerial> m_serial;
};

TEST_CASE_METHOD(SerialPty, "Serial resets stop bits and flow control on open",
                 "[serial]") {
  Fd slave{open(m_slaveName.data(), O_RDWR | O_NOCTTY | O_CLOEXEC)};
  REQUIRE(slave >= 0);
  auto settings = GetSettings(slave);
  constexpr tcflag_t softwareFlow = IXON | IXOFF | IXANY;
  settings.c_iflag |= softwareFlow;
  settings.c_cflag |= CSTOPB | CRTSCTS;
  settings.c_cc[VSTART] = 0;
  settings.c_cc[VSTOP] = 0;
  REQUIRE(ioctl(slave, TCSETS2, &settings) == 0);
  settings = GetSettings(slave);
  REQUIRE((settings.c_iflag & softwareFlow) == softwareFlow);
  REQUIRE((settings.c_cflag & CSTOPB) != 0);
  REQUIRE((settings.c_cflag & CRTSCTS) != 0);
  REQUIRE(settings.c_cc[VSTART] == 0);
  REQUIRE(settings.c_cc[VSTOP] == 0);

  OpenSerial();
  settings = GetSerialSettings();
  CHECK((settings.c_iflag & softwareFlow) == 0);
  CHECK((settings.c_cflag & CSTOPB) == 0);
  CHECK((settings.c_cflag & CRTSCTS) == 0);
  CHECK(settings.c_cc[VSTART] == 0x11);
  CHECK(settings.c_cc[VSTOP] == 0x13);
}

TEST_CASE_METHOD(SerialPty,
                 "Serial rejects duplicate opens before configuration",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialStopBits(m_serial, 20, &status);
  int fd = HAL_GetSerialFD(m_serial, &status);
  REQUIRE(status == 0);
  REQUIRE((GetSerialSettings().c_cflag & CSTOPB) != 0);

  auto alias = "/dev/fd/" + std::to_string(fd);
  for (const char* name : {m_slaveName.data(), alias.data()}) {
    status = 0;
    wpi::util::Handle<HAL_SerialPortHandle, HAL_CloseSerial> duplicate{
        HAL_InitializeSerialPort(name, &status)};
    CHECK(duplicate == HAL_INVALID_HANDLE);
    CHECK(status == HAL_RESOURCE_IS_ALLOCATED);
    CHECK((GetSerialSettings().c_cflag & CSTOPB) != 0);
  }

  m_serial = HAL_INVALID_HANDLE;
  OpenSerial();
}

TEST_CASE_METHOD(SerialPty, "Serial rejects incompatible stop and data bits",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialStopBits(m_serial, 15, &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  auto settings = GetSerialSettings();
  CHECK((settings.c_cflag & CSTOPB) == 0);

  status = 0;
  HAL_SetSerialStopBits(m_serial, 20, &status);
  REQUIRE(status == 0);
  settings = GetSerialSettings();
  REQUIRE((settings.c_cflag & CSTOPB) != 0);

  HAL_SetSerialDataBits(m_serial, 5, &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  settings = GetSerialSettings();
  CHECK((settings.c_cflag & CSIZE) == CS8);
  CHECK((settings.c_cflag & CSTOPB) != 0);

  status = 0;
  HAL_SetSerialStopBits(m_serial, 10, &status);
  REQUIRE(status == 0);
  settings = GetSerialSettings();
  CHECK((settings.c_cflag & CSTOPB) == 0);
}

TEST_CASE_METHOD(SerialPty, "Serial reports framing ignored by the driver",
                 "[serial]") {
  OpenSerial();
  // Linux PTYs force eight data bits and no parity even if TCSETS2 succeeds.
  int32_t status = 0;
  HAL_SetSerialDataBits(m_serial, 7, &status);
  CHECK(status == HAL_SERIAL_PORT_ERROR);
  CHECK((GetSerialSettings().c_cflag & CSIZE) == CS8);

  status = 0;
  HAL_SetSerialParity(m_serial, 2, &status);
  CHECK(status == HAL_SERIAL_PORT_ERROR);
  CHECK((GetSerialSettings().c_cflag & PARENB) == 0);
}

TEST_CASE_METHOD(SerialPty, "Serial flow control modes are mutually exclusive",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  constexpr tcflag_t softwareFlow = IXON | IXOFF;
  HAL_SetSerialFlowControl(m_serial, 1, &status);
  REQUIRE(status == 0);
  auto settings = GetSerialSettings();
  CHECK((settings.c_iflag & softwareFlow) == softwareFlow);
  CHECK((settings.c_cflag & CRTSCTS) == 0);

  HAL_SetSerialFlowControl(m_serial, 2, &status);
  REQUIRE(status == 0);
  settings = GetSerialSettings();
  CHECK((settings.c_iflag & softwareFlow) == 0);
  CHECK((settings.c_cflag & CRTSCTS) != 0);

  HAL_SetSerialFlowControl(m_serial, 0, &status);
  REQUIRE(status == 0);
  settings = GetSerialSettings();
  CHECK((settings.c_iflag & softwareFlow) == 0);
  CHECK((settings.c_cflag & CRTSCTS) == 0);
}

TEST_CASE_METHOD(SerialPty, "Serial retains custom baud through configuration",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialBaudRate(m_serial, 100000, &status);
  REQUIRE(status == 0);
  HAL_SetSerialDataBits(m_serial, 8, &status);
  REQUIRE(status == 0);
  HAL_SetSerialParity(m_serial, 0, &status);
  REQUIRE(status == 0);
  HAL_SetSerialStopBits(m_serial, 10, &status);
  REQUIRE(status == 0);
  HAL_SetSerialFlowControl(m_serial, 1, &status);
  REQUIRE(status == 0);

  auto settings = GetSerialSettings();
  CHECK((settings.c_cflag & CBAUD) == BOTHER);
  CHECK(settings.c_ispeed == 100000);
  CHECK(settings.c_ospeed == 100000);

  HAL_SetSerialBaudRate(m_serial, 115200, &status);
  REQUIRE(status == 0);
  settings = GetSerialSettings();
  CHECK(settings.c_ispeed == 115200);
  CHECK(settings.c_ospeed == 115200);
}

TEST_CASE_METHOD(SerialPty,
                 "Serial can write while a read waits for a response",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 1.0, &status);
  int fd = HAL_GetSerialFD(m_serial, &status);
  REQUIRE(status == 0);

  QueueInput("a");
  pollfd descriptor{fd, POLLIN, 0};
  REQUIRE(poll(&descriptor, 1, 1000) == 1);
  std::array<char, 2> response{};
  int32_t count = 0;
  std::jthread reader{[&] {
    count = HAL_ReadSerial(m_serial, response.data(), response.size(), &status);
  }};

  // Wait until the reader has consumed the first byte and needs the second.
  auto deadline = Clock::now() + 500ms;
  int available;
  do {
    REQUIRE(ioctl(fd, FIONREAD, &available) == 0);
    if (available == 0) {
      break;
    }
    std::this_thread::sleep_for(1ms);
  } while (Clock::now() < deadline);
  REQUIRE(available == 0);

  Write("?");
  CheckOutput("?");
  QueueInput("b");
  reader.join();
  CHECK(status == 0);
  CHECK(count == 2);
  CHECK(std::string_view(response.data(), response.size()) == "ab");
}

TEST_CASE_METHOD(SerialPty, "Serial writes only full buffers until flushed",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialWriteBufferSize(m_serial, 4, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  REQUIRE(status == 0);

  Write("ab");
  CheckNoOutput();
  Write("cdefghijk");
  CheckOutput("abcdefgh");
  HAL_FlushSerial(m_serial, &status);
  REQUIRE(status == 0);
  CheckOutput("ijk");
}

TEST_CASE_METHOD(SerialPty, "Serial handles buffered output changes and reset",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialWriteBufferSize(m_serial, 8, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  REQUIRE(status == 0);

  Write("abcd");
  HAL_SetSerialWriteBufferSize(m_serial, 4, &status);
  REQUIRE(status == 0);
  CheckOutput("abcd");

  Write("ef");
  HAL_ClearSerial(m_serial, &status);
  HAL_FlushSerial(m_serial, &status);
  REQUIRE(status == 0);
  CheckNoOutput();

  Write("gh");
  HAL_SetSerialWriteMode(m_serial, 1, &status);
  REQUIRE(status == 0);
  Write("ij");
  CheckOutput("ghij");
}

TEST_CASE_METHOD(SerialPty, "Serial buffered write times out on a writable tty",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.02, &status);
  HAL_SetSerialWriteBufferSize(m_serial, 1, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  REQUIRE(status == 0);

  constexpr int32_t size = 200'000;
  std::string input(size, 'x');
  std::latch ready{1};
  std::jthread receiver{
      [fd = static_cast<int>(m_master), &ready](std::stop_token stop) {
        std::array<char, 4096> buffer;
        pollfd descriptor{fd, POLLIN, 0};
        ready.count_down();
        while (!stop.stop_requested()) {
          if (poll(&descriptor, 1, 10) == 1) {
            auto count = read(fd, buffer.data(), buffer.size());
            if (count == 0 || (count < 0 && errno != EINTR && errno != EAGAIN &&
                               errno != EWOULDBLOCK)) {
              break;
            }
          }
        }
      }};
  ready.wait();

  auto start = Clock::now();
  auto count = HAL_WriteSerial(m_serial, input.data(), size, &status);
  auto elapsed = Clock::now() - start;
  receiver.request_stop();

  CHECK(status == 0);
  CHECK(count > 0);
  CHECK(count < size);
  CHECK(elapsed < 400ms);
}

TEST_CASE_METHOD(SerialPty, "Serial zero timeout still sends ready buffers",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.0, &status);
  HAL_SetSerialWriteBufferSize(m_serial, 1, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  REQUIRE(status == 0);

  Write("abc");
  CheckOutput("abc");
}

TEST_CASE_METHOD(SerialPty,
                 "Serial read returns queued bytes at buffer size one",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.5, &status);
  HAL_SetSerialReadBufferSize(m_serial, 1, &status);
  REQUIRE(status == 0);
  QueueInput("abc");

  std::array<char, 256> received{};
  auto start = Clock::now();
  auto count =
      HAL_ReadSerial(m_serial, received.data(), received.size(), &status);
  auto elapsed = Clock::now() - start;

  CHECK(status == 0);
  CHECK(count == 3);
  CHECK(std::string_view(received.data(), 3) == "abc");
  CHECK(elapsed < 400ms);
}

TEST_CASE_METHOD(SerialPty, "Serial read waits for its buffer threshold",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.5, &status);
  HAL_SetSerialReadBufferSize(m_serial, 5, &status);
  REQUIRE(status == 0);
  QueueInput("ab");

  ssize_t sent = 0;
  std::jthread sender{[fd = static_cast<int>(m_master), &sent] {
    std::this_thread::sleep_for(30ms);
    sent = write(fd, "cde", 3);
  }};
  std::array<char, 256> received{};
  auto start = Clock::now();
  auto count =
      HAL_ReadSerial(m_serial, received.data(), received.size(), &status);
  auto elapsed = Clock::now() - start;

  sender.join();
  CHECK(sent == 3);
  CHECK(status == 0);
  CHECK(count == 5);
  CHECK(std::string_view(received.data(), 5) == "abcde");
  CHECK(elapsed < 400ms);
}

TEST_CASE_METHOD(SerialPty, "Serial returns a partial read below its threshold",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.05, &status);
  HAL_SetSerialReadBufferSize(m_serial, 5, &status);
  REQUIRE(status == 0);
  QueueInput("ab");

  std::array<char, 256> received{};
  auto start = Clock::now();
  auto count =
      HAL_ReadSerial(m_serial, received.data(), received.size(), &status);
  auto elapsed = Clock::now() - start;

  CHECK(status == 0);
  CHECK(count == 2);
  CHECK(std::string_view(received.data(), 2) == "ab");
  CHECK(elapsed >= 50ms);
}

TEST_CASE_METHOD(SerialPty,
                 "Serial termination takes priority over buffer size",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.2, &status);
  HAL_SetSerialReadBufferSize(m_serial, 1, &status);
  HAL_EnableSerialTermination(m_serial, '\n', &status);
  REQUIRE(status == 0);
  QueueInput("ab\nc");

  std::array<char, 16> received{};
  CHECK(HAL_ReadSerial(m_serial, received.data(), received.size(), &status) ==
        3);
  CHECK(status == 0);
  CHECK(std::string_view(received.data(), 3) == "ab\n");
  CHECK(HAL_ReadSerial(m_serial, received.data(), 1, &status) == 1);
  CHECK(status == 0);
  CHECK(received[0] == 'c');
}

TEST_CASE_METHOD(SerialPty, "Serial read deadline survives interrupted polls",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.1, &status);
  REQUIRE(status == 0);

  struct sigaction action{};
  action.sa_handler = +[](int) {};
  REQUIRE(sigemptyset(&action.sa_mask) == 0);
  struct sigaction previousAction{};
  REQUIRE(sigaction(SIGUSR1, &action, &previousAction) == 0);
  wpi::util::scope_exit restoreAction{
      [&] { sigaction(SIGUSR1, &previousAction, nullptr); }};

  sigset_t signals;
  REQUIRE(sigemptyset(&signals) == 0);
  REQUIRE(sigaddset(&signals, SIGUSR1) == 0);
  sigset_t previousMask;
  REQUIRE(pthread_sigmask(SIG_UNBLOCK, &signals, &previousMask) == 0);
  wpi::util::scope_exit restoreMask{
      [&] { pthread_sigmask(SIG_SETMASK, &previousMask, nullptr); }};

  auto reader = pthread_self();
  std::jthread interrupter{[reader](std::stop_token stop) {
    for (int i = 0; i < 30; ++i) {
      std::this_thread::sleep_for(20ms);
      if (stop.stop_requested()) {
        break;
      }
      pthread_kill(reader, SIGUSR1);
    }
  }};

  char byte;
  auto start = Clock::now();
  auto read = HAL_ReadSerial(m_serial, &byte, 1, &status);
  auto elapsed = Clock::now() - start;
  interrupter.request_stop();

  CHECK(read == 0);
  CHECK(status == 0);
  CHECK(elapsed >= 100ms);
  CHECK(elapsed < 400ms);
}

TEST_CASE_METHOD(SerialPty, "Serial read times out while data keeps arriving",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.02, &status);
  HAL_EnableSerialTermination(m_serial, '\n', &status);
  int fd = HAL_GetSerialFD(m_serial, &status);
  REQUIRE(status == 0);

  constexpr int32_t size = 1'000'000;
  std::string input(size, 'x');
  std::string received(size, '\0');
  auto initial = write(m_master, input.data(), input.size());
  REQUIRE(initial > 0);
  std::jthread sender{[&, sent = static_cast<size_t>(initial)](
                          std::stop_token stop) mutable {
    while (sent < input.size() && !stop.stop_requested()) {
      auto count = write(m_master, input.data() + sent, input.size() - sent);
      if (count > 0) {
        sent += static_cast<size_t>(count);
      } else if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        pollfd descriptor{m_master, POLLOUT, 0};
        poll(&descriptor, 1, 10);
      } else if (count == 0 || errno != EINTR) {
        break;
      }
    }
  }};

  pollfd descriptor{fd, POLLIN, 0};
  REQUIRE(poll(&descriptor, 1, 1000) == 1);
  auto start = Clock::now();
  auto count = HAL_ReadSerial(m_serial, received.data(), size, &status);
  auto elapsed = Clock::now() - start;
  sender.request_stop();

  CHECK(status == 0);
  CHECK(count > 0);
  CHECK(count < size);
  CHECK(elapsed < 400ms);
}

TEST_CASE_METHOD(SerialPty,
                 "Serial partial write timeout allows retrying only the suffix",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.05, &status);
  HAL_SetSerialWriteBufferSize(m_serial, 4, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  int fd = HAL_GetSerialFD(m_serial, &status);
  REQUIRE(status == 0);
  REQUIRE(ioctl(fd, TCXONC, TCOOFF) == 0);

  constexpr std::string_view data = "abcdefgh";
  auto accepted = HAL_WriteSerial(m_serial, data.data(), data.size(), &status);
  REQUIRE(status == 0);
  REQUIRE(accepted == 4);
  CheckNoOutput();

  REQUIRE(ioctl(fd, TCXONC, TCOON) == 0);
  HAL_FlushSerial(m_serial, &status);
  REQUIRE(status == 0);
  Write(data.substr(accepted));
  CheckOutput(data);
}

TEST_CASE_METHOD(SerialPty, "Serial short writes still report disconnection",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialWriteBufferSize(m_serial, 4, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  REQUIRE(status == 0);

  m_master = -1;
  CHECK(HAL_WriteSerial(m_serial, "abcdefgh", 8, &status) == 4);
  CHECK(status == HAL_SERIAL_PORT_ERROR);
}

TEST_CASE_METHOD(SerialPty,
                 "Serial reports a stalled full buffer and retries on flush",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.05, &status);
  HAL_SetSerialWriteBufferSize(m_serial, 4, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  int fd = HAL_GetSerialFD(m_serial, &status);
  REQUIRE(status == 0);
  REQUIRE(ioctl(fd, TCXONC, TCOOFF) == 0);

  CHECK(HAL_WriteSerial(m_serial, "abcd", 4, &status) == 4);
  CHECK(status == HAL_SERIAL_PORT_ERROR);
  CheckNoOutput();

  REQUIRE(ioctl(fd, TCXONC, TCOON) == 0);
  status = 0;
  HAL_FlushSerial(m_serial, &status);
  REQUIRE(status == 0);
  CheckOutput("abcd");
}

TEST_CASE_METHOD(SerialPty, "Serial flush times out on stalled output",
                 "[serial]") {
  OpenSerial();
  int32_t status = 0;
  HAL_SetSerialTimeout(m_serial, 0.1, &status);
  HAL_SetSerialWriteMode(m_serial, 2, &status);
  int fd = HAL_GetSerialFD(m_serial, &status);
  REQUIRE(status == 0);
  REQUIRE(ioctl(fd, TCXONC, TCOOFF) == 0);
  Write("pending");

  auto start = Clock::now();
  HAL_FlushSerial(m_serial, &status);
  auto elapsed = Clock::now() - start;
  CHECK(status == HAL_SERIAL_PORT_ERROR);
  CHECK(elapsed >= 100ms);
  CHECK(elapsed < 400ms);
  CheckNoOutput();

  status = 0;
  HAL_ClearSerial(m_serial, &status);
  REQUIRE(status == 0);
  REQUIRE(ioctl(fd, TCXONC, TCOON) == 0);
  HAL_SetSerialWriteMode(m_serial, 1, &status);
  REQUIRE(status == 0);
  Write("new");
  CheckOutput("new");
}

}  // namespace

#endif  // __FIRST_SYSTEMCORE__
