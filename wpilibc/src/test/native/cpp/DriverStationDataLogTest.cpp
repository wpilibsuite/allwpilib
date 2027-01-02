// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <cstdint>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "wpi/datalog/DataLogReader.hpp"
#include "wpi/datalog/DataLogWriter.hpp"
#include "wpi/driverstation/DriverStation.hpp"
#include "wpi/driverstation/GenericHID.hpp"
#include "wpi/driverstation/POVDirection.hpp"
#include "wpi/simulation/DriverStationSim.hpp"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/raw_ostream.hpp"

// Use a local sender because DriverStation::StartDataLog() has no matching
// stop.
class DataLogSender;
extern DataLogSender* CreateDataLogSender();
extern void InitDataLogSender(DataLogSender* sender, wpi::log::DataLog& log,
                              bool logJoysticks, int64_t timestamp);
extern void SendDataLogSender(DataLogSender* sender, int64_t timestamp);
extern void DeleteDataLogSender(DataLogSender* sender);

TEST_CASE("DriverStation logs only available joystick inputs",
          "[wpilibc][driverstation]") {
  using wpi::sim::DriverStationSim;
  DriverStationSim::ResetData();
  DriverStationSim::SetJoystickButtonsAvailable(0, 0b111);
  DriverStationSim::SetJoystickAxesAvailable(0, 0x1007);
  DriverStationSim::SetJoystickPOVsAvailable(0, 0b111);
  DriverStationSim::SetJoystickButton(0, 1, true);
  DriverStationSim::SetJoystickButton(0, 2, true);
  DriverStationSim::SetJoystickAxis(0, 1, 0.75);
  DriverStationSim::SetJoystickAxis(0, 2, -0.5);
  DriverStationSim::SetJoystickPOV(0, 1, wpi::POVDirection::RIGHT);
  DriverStationSim::SetJoystickPOV(0, 2, wpi::POVDirection::DOWN);
  DriverStationSim::NotifyNewData();

  auto& hid = wpi::DriverStation::GetGenericHID(0);
  CHECK(hid.GetAxesAvailable() == 0b111);
  CHECK(hid.GetAxesMaximumIndex() == 3);

  std::vector<uint8_t> data;
  wpi::log::DataLogWriter log{
      std::make_unique<wpi::util::raw_uvector_ostream>(data)};
  std::unique_ptr<DataLogSender, decltype(&DeleteDataLogSender)> sender{
      CreateDataLogSender(), DeleteDataLogSender};
  InitDataLogSender(sender.get(), log, true, 1);

  DriverStationSim::SetJoystickButtonsAvailable(0, 0b101);
  DriverStationSim::SetJoystickAxesAvailable(0, 0x1005);
  DriverStationSim::SetJoystickPOVsAvailable(0, 0b101);
  DriverStationSim::NotifyNewData();
  SendDataLogSender(sender.get(), 2);

  // Changes to unavailable inputs should not produce more records.
  DriverStationSim::SetJoystickButton(0, 1, false);
  DriverStationSim::SetJoystickAxis(0, 1, 0.25);
  DriverStationSim::SetJoystickPOV(0, 1, wpi::POVDirection::UP);
  DriverStationSim::NotifyNewData();
  SendDataLogSender(sender.get(), 3);
  DriverStationSim::ResetData();
  DriverStationSim::NotifyNewData();

  log.Flush();
  wpi::log::DataLogReader reader{
      wpi::util::MemoryBuffer::GetMemBufferCopy(data, "test")};
  std::unordered_map<int, std::string_view> names;
  std::vector<std::vector<int>> buttons;
  std::vector<std::vector<float>> axes;
  std::vector<std::vector<int64_t>> povs;
  for (const auto& record : reader) {
    if (record.IsStart()) {
      wpi::log::StartRecordData start;
      REQUIRE(record.GetStartData(&start));
      names.emplace(start.entry, start.name);
    } else if (names[record.GetEntry()] == "DS:joystick0/buttons") {
      REQUIRE(record.GetBooleanArray(&buttons.emplace_back()));
    } else if (names[record.GetEntry()] == "DS:joystick0/axes") {
      REQUIRE(record.GetFloatArray(&axes.emplace_back()));
    } else if (names[record.GetEntry()] == "DS:joystick0/povs") {
      REQUIRE(record.GetIntegerArray(&povs.emplace_back()));
    }
  }
  CHECK(buttons == std::vector<std::vector<int>>{{0, 1, 1}, {0, 0, 1}});
  CHECK(axes ==
        std::vector<std::vector<float>>{{0, 0.75f, -0.5f}, {0, 0, -0.5f}});
  CHECK(povs == std::vector<std::vector<int64_t>>{{0, 2, 4}, {0, 0, 4}});
}
