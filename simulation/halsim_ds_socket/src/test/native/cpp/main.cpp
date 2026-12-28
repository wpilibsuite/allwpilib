// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string_view>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/HAL.h"
#include "wpi/hal/UsageReporting.hpp"
#include "wpi/nt/NetworkTableInstance.hpp"
#include "wpi/nt/StringTopic.hpp"
#include "wpi/util/Synchronization.hpp"

extern "C" int HALSIM_InitExtension(void);

namespace {

bool IsCatchListCommand(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    std::string_view arg{argv[i]};
    if (arg == "--list-tests" || arg == "--list-tags" ||
        arg == "--list-reporters" || arg == "--list-listeners") {
      return true;
    }
  }
  return false;
}

}  // namespace

TEST_CASE("HALSimDSSocket RuntimeType", "[simulation][halsim_ds_socket]") {
  CHECK(HAL_RuntimeType::HAL_RUNTIME_SIMULATION == HAL_GetRuntimeType());
}

// Opt in explicitly because the extension binds the simulation ports.
TEST_CASE("HALSimDSSocket UsageAndVersions",
          "[simulation][halsim_ds_socket][.]") {
  REQUIRE(HALSIM_InitExtension() == 0);
  HAL_ReportUsage("Language", "C++");
  CHECK(HAL_PublishWpilibVersion("2027.1.0 (C++)") == 0);
  CHECK(HAL_PublishVersion("Library", "1.2.3") == 0);
  CHECK(HAL_PublishCanVersion(3, 1234567, "Device", "4.5.6") == 0);
  CHECK(HAL_PublishVersion("Invalid/Name", "1.0") != 0);

  // Read the reports from the same simulation system server as the daemon.
  auto nt = wpi::nt::NetworkTableInstance::Create();
  nt.SetServer("127.0.0.1", 6810);
  nt.StartClient("HALSimDSSocketTest");
  auto checkReport = [&](std::string_view path, std::string_view expected) {
    CAPTURE(path);
    auto sub = nt.GetStringTopic(path).Subscribe("");
    REQUIRE(wpi::util::WaitForObject(sub.GetHandle(), 30.0, nullptr));
    CHECK(sub.Get() == expected);
  };
  checkReport("/Netcomm/Reporting/Usage/Language", "C++");
  checkReport("/Netcomm/Reporting/Versions/31/0/WPILib", "2027.1.0 (C++)");
  checkReport("/Netcomm/Reporting/Versions/31/0/Library", "1.2.3");
  checkReport("/Netcomm/Reporting/Versions/3/1234567/Device", "4.5.6");
  nt.StopClient();
  wpi::nt::NetworkTableInstance::Destroy(nt);
}

int main(int argc, char** argv) {
  if (!IsCatchListCommand(argc, argv)) {
    HAL_Initialize();
  }
  return Catch::Session().run(argc, argv);
}
