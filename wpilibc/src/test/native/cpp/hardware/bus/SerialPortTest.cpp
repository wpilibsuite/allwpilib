// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/bus/SerialPort.hpp"

#ifdef __FIRST_SYSTEMCORE__
#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <cstdlib>
#include <utility>
#endif

#include <catch2/catch_test_macros.hpp>

TEST_CASE("SerialPort stays closed when the port is missing",
          "[wpilibc][serial]") {
  wpi::SerialPort port{115200, "/dev/wpilib-missing-serial-port"};
  CHECK_FALSE(port.IsOpen());

  port.SetReadBufferSize(1);
  port.EnableTermination();
  CHECK(port.GetBytesReceived() == 0);
  char buffer = 'x';
  CHECK(port.Read(&buffer, 1) == 0);
  CHECK(buffer == 'x');
  CHECK(port.Write("test") == 0);
  port.Flush();
  port.Reset();
}

#ifdef __FIRST_SYSTEMCORE__
TEST_CASE("SerialPort releases the port when configuration fails",
          "[wpilibc][serial]") {
  wpi::util::Handle<int, close, -1> master{
      posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC)};
  REQUIRE(master >= 0);
  REQUIRE(grantpt(master) == 0);
  REQUIRE(unlockpt(master) == 0);
  std::array<char, 64> name{};
  REQUIRE(ptsname_r(master, name.data(), name.size()) == 0);

  wpi::SerialPort invalid{115200, name.data(), 9};
  CHECK_FALSE(invalid.IsOpen());

  wpi::SerialPort port{115200, name.data()};
  REQUIRE(port.IsOpen());
  wpi::SerialPort duplicate{115200, name.data()};
  CHECK_FALSE(duplicate.IsOpen());

  auto moved = std::move(port);
  CHECK(moved.IsOpen());
  CHECK_FALSE(port.IsOpen());
}
#endif
