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
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#include <asm/termbits.h>
#include <catch2/catch_test_macros.hpp>

#include "wpi/util/Handle.hpp"

namespace {

using Fd = wpi::util::Handle<int, close, -1>;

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

TEST_CASE_METHOD(SerialPty, "Serial opens without inherited flow control",
                 "[serial]") {
  Fd slave{open(m_slaveName.data(), O_RDWR | O_NOCTTY | O_CLOEXEC)};
  REQUIRE(slave >= 0);
  auto settings = GetSettings(slave);
  constexpr tcflag_t softwareFlow = IXON | IXOFF | IXANY;
  settings.c_iflag |= softwareFlow;
  settings.c_cflag |= CRTSCTS;
  REQUIRE(ioctl(slave, TCSETS2, &settings) == 0);
  settings = GetSettings(slave);
  REQUIRE((settings.c_iflag & softwareFlow) == softwareFlow);
  REQUIRE((settings.c_cflag & CRTSCTS) != 0);

  OpenSerial();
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

}  // namespace

#endif  // __FIRST_SYSTEMCORE__
