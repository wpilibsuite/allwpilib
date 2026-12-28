// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/Main.h"

#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WebServerClientTest.hpp"
#include "wpi/hal/DriverStation.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/simulation/DIOData.h"
#include "wpi/hal/simulation/DriverStationData.h"
#include "wpi/halsim/ws_server/HALSimWSServer.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/util/print.hpp"
#include "wpi/util/string.hpp"

using namespace wpilibws;

template <typename Predicate>
static bool WaitUntil(Predicate ready) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
  while (!ready()) {
    if (std::chrono::steady_clock::now() >= deadline) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  return true;
}

struct WebServerIntegrationTest {
  WebServerIntegrationTest() {
    // Initialize server
    m_server.Initialize();

    // Create and initialize client
    m_server.runner.ExecSync([=, this](auto& loop) {
      m_webserverClient = std::make_shared<WebServerClientTest>(loop);
      m_webserverClient->Initialize();
    });
  }

  bool WaitForConnection() {
    return WaitUntil([&] {
      bool connected = false;
      m_server.runner.ExecSync(
          [&](auto&) { connected = m_webserverClient->IsConnectedWS(); });
      return connected;
    });
  }

  template <typename Matches>
  wpi::util::json WaitForMessage(std::string_view type, Matches matches) {
    wpi::util::json msg;
    bool found = WaitUntil([&] {
      std::vector<wpi::util::json> messages;
      m_server.runner.ExecSync(
          [&](auto&) { messages = m_webserverClient->TakeMessages(); });
      for (auto& candidate : messages) {
        auto kind = candidate.lookup("type");
        auto data = candidate.lookup("data");
        if (kind && kind->get_string() == type && data &&
            matches(candidate, *data)) {
          msg = std::move(candidate);
          return true;
        }
      }
      return false;
    });
    REQUIRE(found);
    return msg;
  }

  std::shared_ptr<WebServerClientTest> m_webserverClient;
  HALSimWSServer m_server;
};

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

TEST_CASE("WebServerIntegrationTest DigitalOutput",
          "[simulation][halsim_ws_server][.]") {
  WebServerIntegrationTest test;

  // Create expected results
  const bool EXPECTED_VALUE = false;
  const int PIN = 0;
  HALSIM_SetDIOValue(PIN, !EXPECTED_VALUE);
  REQUIRE(test.WaitForConnection());
  HALSIM_SetDIOValue(PIN, EXPECTED_VALUE);

  // Get values from JSON message
  std::string test_type;
  std::string test_device;
  bool test_value = true;  // Default value from HAL initialization
  try {
    auto msg =
        test.WaitForMessage("DIO", [&](const auto& message, const auto& data) {
          auto value = data.lookup("<>value");
          return message.at("device").get_string() == std::to_string(PIN) &&
                 value && value->is_bool() &&
                 value->get_bool() == EXPECTED_VALUE;
        });
    test_type = msg.at("type").get_string();
    test_device = msg.at("device").get_string();
    auto& data = msg.at("data");
    if (auto val = data.lookup("<>value"); val && val->is_bool()) {
      test_value = val->get_bool();
    }
  } catch (std::logic_error& e) {
    wpi::util::print(stderr, "Error with incoming message: {}\n", e.what());
  }

  // Compare results
  CHECK("DIO" == test_type);
  CHECK(std::to_string(PIN) == test_device);
  CHECK(EXPECTED_VALUE == test_value);
}

TEST_CASE("WebServerIntegrationTest DigitalInput",
          "[simulation][halsim_ws_server][.]") {
  WebServerIntegrationTest test;

  // Create expected results
  const bool EXPECTED_VALUE = false;
  const int PIN = 0;
  HALSIM_SetDIOValue(PIN, !EXPECTED_VALUE);
  REQUIRE(test.WaitForConnection());
  test.m_server.runner.ExecSync([&](auto&) {
    wpi::util::json msg = wpi::util::json::object();
    msg["type"] = "DIO";
    msg["device"] = std::to_string(PIN);
    msg["data"] = wpi::util::json::object("<>value", EXPECTED_VALUE);
    wpi::util::print("***** Input JSON: {}\n", msg.to_string());
    test.m_webserverClient->SendMessage(msg);
  });
  REQUIRE(WaitUntil([&] {
    return static_cast<bool>(HALSIM_GetDIOValue(PIN)) == EXPECTED_VALUE;
  }));

  // Compare results
  bool test_value = HALSIM_GetDIOValue(PIN);
  CHECK(EXPECTED_VALUE == test_value);
}

TEST_CASE("WebServerIntegrationTest DriverStation",
          "[simulation][halsim_ws_server]") {
  WebServerIntegrationTest test;

  // Create expected results
  const bool EXPECTED_VALUE = true;
  HALSIM_SetDriverStationEnabled(false);
  REQUIRE(test.WaitForConnection());
  test.m_server.runner.ExecSync([&](auto&) {
    auto data = wpi::util::json::object();
    data[">enabled"] = EXPECTED_VALUE;
    data[">new_data"] = true;
    wpi::util::json msg = wpi::util::json::object();
    msg["type"] = "DriverStation";
    msg["device"] = "";
    msg["data"] = std::move(data);
    wpi::util::print("***** Input JSON: {}\n", msg.to_string());
    test.m_webserverClient->SendMessage(msg);
  });
  REQUIRE(WaitUntil([&] {
    HAL_RefreshDSData();
    HAL_ControlWord word;
    HAL_GetControlWord(&word);
    return static_cast<bool>(HAL_ControlWord_IsEnabled(word)) == EXPECTED_VALUE;
  }));

  // Compare results
  HAL_ControlWord cw;
  HAL_GetControlWord(&cw);
  bool test_value = HAL_ControlWord_IsEnabled(cw);
  CHECK(EXPECTED_VALUE == test_value);
}

TEST_CASE("WebServerIntegrationTest DriverStation OpMode",
          "[simulation][halsim_ws_server]") {
  WebServerIntegrationTest test;

  REQUIRE(test.WaitForConnection());

  // Register an OpMode
  const int64_t EXPECTED_ID =
      HAL_MakeOpModeId(HAL_ROBOT_MODE_TELEOPERATED, 0x00FEDCBA98765432LL);
  HAL_OpModeOption option{EXPECTED_ID,
                          wpi::util::make_string("My Teleop"),
                          wpi::util::make_string("Group"),
                          wpi::util::make_string("Description"),
                          -1,
                          -1};
  HAL_SetOpModeOptions(&option, 1);

  // Get values from JSON message
  std::string test_type;
  std::string test_id;
  std::string test_name;
  std::string test_group;
  std::string test_description;
  int test_robot_mode = HAL_ROBOT_MODE_UNKNOWN;
  auto msg =
      test.WaitForMessage("DriverStation", [](const auto&, const auto& data) {
        // The initial snapshot sent at connection can have an empty option
        // list.
        auto options = data.lookup("<opModes");
        return options && !options->get_array().empty();
      });
  try {
    test_type = msg.at("type").get_string();
    auto& options = msg.at("data").at("<opModes").get_array();
    REQUIRE(options.size() == 1u);
    test_id = options[0].at("id").get_string();
    test_name = options[0].at("name").get_string();
    test_group = options[0].at("group").get_string();
    test_description = options[0].at("description").get_string();
    test_robot_mode = options[0].at("robotMode").get_int();
  } catch (std::logic_error& e) {
    wpi::util::print(stderr, "Error with incoming message: {}\n", e.what());
  }

  CHECK("DriverStation" == test_type);
  CHECK(std::to_string(EXPECTED_ID) == test_id);
  CHECK("My Teleop" == test_name);
  CHECK("Group" == test_group);
  CHECK("Description" == test_description);
  CHECK(HAL_ROBOT_MODE_TELEOPERATED == test_robot_mode);

  // Select the OpMode using the ID received from the server
  test.m_server.runner.ExecSync([&](auto& loop) {
    auto data = wpi::util::json::object();
    data[">robotMode"] = static_cast<int>(HAL_ROBOT_MODE_TELEOPERATED);
    data[">opMode"] = test_id;
    data[">new_data"] = true;
    wpi::util::json msg = wpi::util::json::object();
    msg["type"] = "DriverStation";
    msg["device"] = "";
    msg["data"] = std::move(data);
    wpi::util::print("***** Input JSON: {}\n", msg.to_string());
    test.m_webserverClient->SendMessage(msg);
  });

  REQUIRE(WaitUntil([&] {
    HAL_RefreshDSData();
    HAL_ControlWord word;
    HAL_GetControlWord(&word);
    return HAL_ControlWord_GetOpModeId(word) == EXPECTED_ID;
  }));

  // Compare results
  HAL_ControlWord cw;
  HAL_GetControlWord(&cw);
  CHECK(EXPECTED_ID == HAL_ControlWord_GetOpModeId(cw));

  HAL_SetOpModeOptions(nullptr, 0);
  HALSIM_SetDriverStationOpMode(0);
  HALSIM_SetDriverStationRobotMode(HAL_ROBOT_MODE_UNKNOWN);
}

int main(int argc, char* argv[]) {
  if (!IsCatchListCommand(argc, argv)) {
    HAL_Initialize();
  }
  return Catch::Session().run(argc, argv);
}
