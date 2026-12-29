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

#include "wpi/system/Errors.hpp"

TEST_CASE("SerialPort rejects invalid settings even without a device",
          "[wpilibc][serial]") {
  using Port = wpi::SerialPort;
  constexpr auto name = "/dev/wpilib-missing-serial-port";
  CHECK_THROWS_AS(Port(-1, name), wpi::RuntimeError);
  CHECK_THROWS_AS(Port(115200, name, 9), wpi::RuntimeError);
  CHECK_THROWS_AS(Port(115200, name, 8, Port::Parity{5}), wpi::RuntimeError);
  CHECK_THROWS_AS(Port(115200, name, 8, Port::Parity::NONE, Port::StopBits{}),
                  wpi::RuntimeError);
  CHECK_THROWS_AS(Port(115200, name, 8, Port::Parity::NONE, Port::StopBits{12}),
                  wpi::RuntimeError);
  CHECK_THROWS_AS(
      Port(115200, name, 8, Port::Parity::NONE, Port::StopBits::ONE_POINT_FIVE),
      wpi::RuntimeError);
  CHECK_THROWS_AS(
      Port(115200, name, 5, Port::Parity::NONE, Port::StopBits::TWO),
      wpi::RuntimeError);
}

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
TEST_CASE("SerialPort releases failed opens and rejects duplicate ownership",
          "[wpilibc][serial]") {
  wpi::util::Handle<int, close, -1> master{
      posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC)};
  REQUIRE(master >= 0);
  REQUIRE(grantpt(master) == 0);
  REQUIRE(unlockpt(master) == 0);
  std::array<char, 64> name{};
  REQUIRE(ptsname_r(master, name.data(), name.size()) == 0);

  // Linux pseudoterminals only support eight data bits.
  wpi::SerialPort unsupported{115200, name.data(), 7};
  CHECK_FALSE(unsupported.IsOpen());

  wpi::SerialPort port{115200, name.data()};
  REQUIRE(port.IsOpen());
  CHECK_THROWS_AS(wpi::SerialPort(115200, name.data()), wpi::RuntimeError);
  CHECK(port.GetBytesReceived() == 0);

  auto moved = std::move(port);
  CHECK(moved.IsOpen());
  CHECK_FALSE(port.IsOpen());
}
#endif
