// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/framework/OpModeRobot.hpp"

#include <sys/types.h>

#include <format>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "wpi/driverstation/RobotState.hpp"
#include "wpi/simulation/DriverStationSim.hpp"
#include "wpi/simulation/SimHooks.hpp"
#include "wpi/util/Color.hpp"
#include "wpi/util/string.hpp"

inline constexpr auto PERIOD = 20_ms;

namespace {
class OpModeRobotTest {
 public:
  OpModeRobotTest() {
    wpi::sim::PauseTiming();
    wpi::sim::SetProgramStarted(false);
    wpi::sim::DriverStationSim::ResetData();
    wpi::RobotState::ClearOpModes();
  }

  ~OpModeRobotTest() {
    wpi::sim::ResumeTiming();
    wpi::nt::ResetInstance(wpi::nt::GetDefaultInstance());
  }
};

class MockRobot;

class MockOpMode : public wpi::OpMode {
 public:
  std::atomic<uint32_t> m_disabledPeriodicCount{0};
  std::atomic<uint32_t> m_startCount{0};
  std::atomic<uint32_t> m_periodicCount{0};
  std::atomic<uint32_t> m_endCount{0};
  std::atomic<uint32_t> m_closeCount{0};

  MockOpMode() = default;
  ~MockOpMode() override { m_closeCount++; }
  void DisabledPeriodic() override { m_disabledPeriodicCount++; }
  void Start() override { m_startCount++; }
  void Periodic() override { m_periodicCount++; }
  void End() override { m_endCount++; }
};

class OneArgOpMode : public wpi::OpMode {
 public:
  explicit OneArgOpMode(MockRobot& robot) {}
  void Start() override {}
  void End() override {}
};

class MockRobot : public wpi::OpModeRobot<MockRobot> {
 public:
  std::atomic<uint32_t> m_driverStationConnectedCount{0};
  std::atomic<uint32_t> m_nonePeriodicCount{0};

  // RobotPeriodic method counter
  std::atomic<uint32_t> m_robotPeriodicCount{0};

  // Disabled method counters
  std::atomic<uint32_t> m_disabledStartCount{0};
  std::atomic<uint32_t> m_disabledPeriodicCount{0};
  std::atomic<uint32_t> m_disabledEndCount{0};

  MockRobot() = default;

  void DriverStationConnected() override { m_driverStationConnectedCount++; }

  void NonePeriodic() override { m_nonePeriodicCount++; }

  void RobotPeriodic() override { m_robotPeriodicCount++; }

  void DisabledStart() override { m_disabledStartCount++; }

  void DisabledPeriodic() override { m_disabledPeriodicCount++; }

  void DisabledEnd() override { m_disabledEndCount++; }
};

// Robot with a single teleop MockOpMode that exposes the most recently created
// instance. The pointer is only valid until the opmode is destroyed.
class SingleOpModeRobot : public MockRobot {
 public:
  std::atomic<MockOpMode*> m_opMode{nullptr};

  SingleOpModeRobot() {
    AddOpModeFactory(wpi::RobotMode::TELEOPERATED, "MockOpMode", [this] {
      auto opMode = std::make_unique<MockOpMode>();
      m_opMode = opMode.get();
      return opMode;
    });
    PublishOpModes();
  }
};

int64_t GetOnlyOpModeId() {
  auto options = wpi::sim::DriverStationSim::GetOpModeOptions();
  REQUIRE(options.size() == 1u);
  return options[0].id;
}

// Shared event log written by the robot thread and read by the test thread.
class EventLog {
 public:
  void Add(std::string event) {
    std::scoped_lock lock{m_mutex};
    m_events.push_back(std::move(event));
  }

  std::vector<std::string> Get() {
    std::scoped_lock lock{m_mutex};
    return m_events;
  }

  void Clear() {
    std::scoped_lock lock{m_mutex};
    m_events.clear();
  }

 private:
  std::mutex m_mutex;
  std::vector<std::string> m_events;
};

// Registers handlers for all four events that append
// "<tag>:<event>:<opModeName>" to a shared log. Returns the registration IDs.
std::vector<int> AddLoggingListeners(wpi::OpModeRobotBase& robot,
                                     const std::string& tag, EventLog& log) {
  auto logger = [tag, &log](std::string_view event) {
    return [tag, event, &log](std::string_view name, wpi::OpMode&) {
      log.Add(std::format("{}:{}:{}", tag, event, name));
    };
  };
  return {robot.AddOpModeSelectListener(logger("select")),
          robot.AddOpModeStartListener(logger("start")),
          robot.AddOpModeStopListener(logger("stop")),
          robot.AddOpModeCloseListener(logger("close"))};
}

void SelectTeleop(bool enabled) {
  wpi::sim::DriverStationSim::SetDsAttached(true);
  wpi::sim::DriverStationSim::SetRobotMode(wpi::RobotMode::TELEOPERATED);
  wpi::sim::DriverStationSim::SetOpMode(GetOnlyOpModeId());
  wpi::sim::DriverStationSim::SetEnabled(enabled);
  wpi::sim::DriverStationSim::NotifyNewData();
}
}  // namespace

static_assert(wpi::ConstructibleOpMode<MockOpMode, MockRobot>);
static_assert(wpi::ConstructibleOpMode<OneArgOpMode, MockRobot>);

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest AddOpMode", "[wpilibc]") {
  struct MyMockRobot : public MockRobot {
    MyMockRobot() {
      AddOpMode<MockOpMode>(wpi::RobotMode::AUTONOMOUS, "NoArgOpMode-Auto",
                            "Group", "Description", wpi::util::Color::WHITE,
                            wpi::util::Color::BLACK);
      AddOpMode<OneArgOpMode>(wpi::RobotMode::UTILITY, "OneArgOpMode-Test",
                              "Group", "Description", wpi::util::Color::WHITE,
                              wpi::util::Color::BLACK);
      AddOpMode<MockOpMode>(wpi::RobotMode::TELEOPERATED, "NoArgOpMode");
      AddOpMode<OneArgOpMode>(wpi::RobotMode::TELEOPERATED, "OneArgOpMode");
      PublishOpModes();
    }
  };
  MyMockRobot robot;

  auto options = wpi::sim::DriverStationSim::GetOpModeOptions();
  REQUIRE(options.size() == 4u);
  int indexes[4] = {-1, -1, -1, -1};
  for (size_t i = 0; i < options.size(); ++i) {
    auto name = wpi::util::to_string_view(&options[i].name);
    if (name == "NoArgOpMode-Auto") {
      indexes[0] = i;
    } else if (name == "OneArgOpMode-Test") {
      indexes[1] = i;
    } else if (name == "NoArgOpMode") {
      indexes[2] = i;
    } else if (name == "OneArgOpMode") {
      indexes[3] = i;
    }
  }

  int i = indexes[0];
  REQUIRE(i != -1);
  CHECK(wpi::util::to_string_view(&options[i].group) == "Group");
  CHECK(wpi::util::to_string_view(&options[i].description) == "Description");
  CHECK(options[i].textColor == 0xffffff);
  CHECK(options[i].backgroundColor == 0x000000);

  i = indexes[1];
  REQUIRE(i != -1);
  CHECK(wpi::util::to_string_view(&options[i].group) == "Group");
  CHECK(wpi::util::to_string_view(&options[i].description) == "Description");
  CHECK(options[i].textColor == 0xffffff);
  CHECK(options[i].backgroundColor == 0x000000);

  i = indexes[2];
  REQUIRE(i != -1);
  CHECK(wpi::util::to_string_view(&options[i].group) == "");
  CHECK(wpi::util::to_string_view(&options[i].description) == "");
  CHECK(options[i].textColor == -1);
  CHECK(options[i].backgroundColor == -1);

  i = indexes[3];
  REQUIRE(i != -1);
  CHECK(wpi::util::to_string_view(&options[i].group) == "");
  CHECK(wpi::util::to_string_view(&options[i].description) == "");
  CHECK(options[i].textColor == -1);
  CHECK(options[i].backgroundColor == -1);
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest ClearOpModes", "[wpilibc]") {
  struct MyMockRobot : public MockRobot {
    MyMockRobot() {
      AddOpMode<MockOpMode>(wpi::RobotMode::TELEOPERATED, "NoArgOpMode");
      AddOpMode<OneArgOpMode>(wpi::RobotMode::TELEOPERATED, "OneArgOpMode");
      PublishOpModes();
    }
  };
  MyMockRobot robot;

  robot.ClearOpModes();
  auto options = wpi::sim::DriverStationSim::GetOpModeOptions();
  CHECK(options.empty());
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest RemoveOpMode", "[wpilibc]") {
  struct MyMockRobot : public MockRobot {
    MyMockRobot() {
      AddOpMode<MockOpMode>(wpi::RobotMode::TELEOPERATED, "NoArgOpMode");
      AddOpMode<OneArgOpMode>(wpi::RobotMode::TELEOPERATED, "OneArgOpMode");
      PublishOpModes();
    }
  };
  MyMockRobot robot;

  robot.RemoveOpMode(wpi::RobotMode::TELEOPERATED, "NoArgOpMode");
  robot.PublishOpModes();
  auto options = wpi::sim::DriverStationSim::GetOpModeOptions();
  REQUIRE(options.size() == 1u);
  CHECK(wpi::util::to_string_view(&options[0].name) == "OneArgOpMode");
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest NonePeriodic", "[wpilibc]") {
  struct MyMockRobot : public MockRobot {
    MyMockRobot() {
      AddOpMode<MockOpMode>(wpi::RobotMode::TELEOPERATED, "NoArgOpMode");
      AddOpMode<OneArgOpMode>(wpi::RobotMode::TELEOPERATED, "OneArgOpMode");
      PublishOpModes();
    }
  };
  MyMockRobot robot;

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  // Time step to get periodic calls on 20 ms robot loop
  wpi::sim::StepTiming(110_ms);
  CHECK(robot.m_nonePeriodicCount.load() == 5u);

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest RobotPeriodic",
                 "[wpilibc]") {
  struct MyMockRobot : public MockRobot {
    MyMockRobot() {
      AddOpMode<MockOpMode>(wpi::RobotMode::TELEOPERATED, "TestOpMode");
      PublishOpModes();
    }
  };
  MyMockRobot robot;

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  // RobotPeriodic should be called regardless of state
  CHECK(robot.m_robotPeriodicCount.load() == 0u);

  // Step timing to allow callbacks to execute
  wpi::sim::StepTiming(PERIOD);
  CHECK(robot.m_robotPeriodicCount.load() == 1u);

  // Additional time steps should continue calling RobotPeriodic
  wpi::sim::StepTiming(PERIOD);
  CHECK(robot.m_robotPeriodicCount.load() == 2u);

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest DisabledOnStartup",
                 "[wpilibc]") {
  MockRobot robot;

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  wpi::sim::DriverStationSim::SetEnabled(false);
  wpi::sim::DriverStationSim::NotifyNewData();

  CHECK(robot.m_disabledStartCount.load() == 0u);
  CHECK(robot.m_disabledPeriodicCount.load() == 0u);

  // DisabledStart and DisabledPeriodic both run on the first loop
  wpi::sim::StepTiming(PERIOD);
  CHECK(robot.m_disabledStartCount.load() == 1u);
  CHECK(robot.m_disabledPeriodicCount.load() == 1u);
  CHECK(robot.m_disabledEndCount.load() == 0u);

  wpi::sim::StepTiming(PERIOD);
  CHECK(robot.m_disabledStartCount.load() == 1u);
  CHECK(robot.m_disabledPeriodicCount.load() == 2u);
  CHECK(robot.m_disabledEndCount.load() == 0u);

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest OpModeLifecycle",
                 "[wpilibc]") {
  SingleOpModeRobot robot;

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  wpi::sim::DriverStationSim::SetDsAttached(true);
  wpi::sim::DriverStationSim::SetEnabled(false);
  wpi::sim::DriverStationSim::SetRobotMode(wpi::RobotMode::TELEOPERATED);
  wpi::sim::DriverStationSim::SetOpMode(GetOnlyOpModeId());
  wpi::sim::DriverStationSim::NotifyNewData();

  // First loop: opmode is created and both disabled periodics run once
  wpi::sim::StepTiming(PERIOD);
  MockOpMode* opMode = robot.m_opMode.load();
  REQUIRE(opMode != nullptr);
  CHECK(robot.m_disabledStartCount.load() == 1u);
  CHECK(robot.m_disabledPeriodicCount.load() == 1u);
  CHECK(opMode->m_disabledPeriodicCount.load() == 1u);
  CHECK(opMode->m_startCount.load() == 0u);

  wpi::sim::StepTiming(PERIOD);
  CHECK(robot.m_disabledStartCount.load() == 1u);
  CHECK(robot.m_disabledPeriodicCount.load() == 2u);
  CHECK(opMode->m_disabledPeriodicCount.load() == 2u);

  // Enable: DisabledEnd runs and the opmode starts
  wpi::sim::DriverStationSim::SetEnabled(true);
  wpi::sim::DriverStationSim::NotifyNewData();
  wpi::sim::StepTiming(PERIOD);
  CHECK(robot.m_disabledEndCount.load() == 1u);
  CHECK(robot.m_disabledPeriodicCount.load() == 2u);
  CHECK(opMode->m_disabledPeriodicCount.load() == 2u);
  CHECK(opMode->m_startCount.load() == 1u);
  CHECK(opMode->m_endCount.load() == 0u);

  // Disable: the opmode ends and DisabledStart runs again
  wpi::sim::DriverStationSim::SetEnabled(false);
  wpi::sim::DriverStationSim::NotifyNewData();
  wpi::sim::StepTiming(PERIOD);
  CHECK(robot.m_disabledStartCount.load() == 2u);
  CHECK(robot.m_disabledPeriodicCount.load() == 3u);
  CHECK(robot.m_disabledEndCount.load() == 1u);

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest ListenerLifecycleEvents",
                 "[wpilibc]") {
  using Events = std::vector<std::string>;
  EventLog log;
  SingleOpModeRobot robot;
  AddLoggingListeners(robot, "A", log);

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  // Selected while disabled: only select fires
  SelectTeleop(false);
  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"A:select:MockOpMode"});

  // Enabled: start fires
  SelectTeleop(true);
  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"A:select:MockOpMode", "A:start:MockOpMode"});

  // Disabled: stop then close fire
  log.Clear();
  SelectTeleop(false);
  wpi::sim::StepTiming(PERIOD);
  auto events = log.Get();
  REQUIRE(events.size() >= 2u);
  CHECK(events[0] == "A:stop:MockOpMode");
  CHECK(events[1] == "A:close:MockOpMode");

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest ListenerOrdering",
                 "[wpilibc]") {
  using Events = std::vector<std::string>;
  EventLog log;
  SingleOpModeRobot robot;
  AddLoggingListeners(robot, "A", log);
  AddLoggingListeners(robot, "B", log);

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  SelectTeleop(true);
  wpi::sim::StepTiming(PERIOD);
  // Select and start run in registration order
  CHECK(log.Get() == Events{"A:select:MockOpMode", "B:select:MockOpMode",
                            "A:start:MockOpMode", "B:start:MockOpMode"});

  log.Clear();
  SelectTeleop(false);
  wpi::sim::StepTiming(PERIOD);
  // Stop and close run in reverse registration order
  auto events = log.Get();
  REQUIRE(events.size() >= 4u);
  CHECK(Events(events.begin(), events.begin() + 4) ==
        Events{"B:stop:MockOpMode", "A:stop:MockOpMode", "B:close:MockOpMode",
               "A:close:MockOpMode"});

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest RemoveListener",
                 "[wpilibc]") {
  using Events = std::vector<std::string>;
  EventLog log;
  SingleOpModeRobot robot;
  auto removed = AddLoggingListeners(robot, "removed", log);
  AddLoggingListeners(robot, "kept", log);
  for (int id : removed) {
    robot.RemoveListener(id);
  }

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  SelectTeleop(true);
  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"kept:select:MockOpMode", "kept:start:MockOpMode"});

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest,
                 "OpModeRobotTest SelectListenerNotifyImmediately",
                 "[wpilibc]") {
  using Events = std::vector<std::string>;
  EventLog log;
  SingleOpModeRobot robot;
  auto logger = [&log](std::string tag) {
    return [tag, &log](std::string_view name, wpi::OpMode&) {
      log.Add(std::format("{}:{}", tag, name));
    };
  };

  // Nothing selected yet: no immediate call, but later selections are still
  // delivered
  robot.AddOpModeSelectListener(logger("early"), true);
  CHECK(log.Get().empty());

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  SelectTeleop(false);
  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"early:MockOpMode"});

  // Already selected: notifyImmediately fires during registration; the default
  // does not
  log.Clear();
  robot.AddOpModeSelectListener(logger("immediate"), true);
  robot.AddOpModeSelectListener(logger("deferred"), false);
  robot.AddOpModeSelectListener(logger("default"));
  CHECK(log.Get() == Events{"immediate:MockOpMode"});

  // The same selection is not delivered again on later loops
  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"immediate:MockOpMode"});

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest,
                 "OpModeRobotTest StartListenerNotifyImmediately",
                 "[wpilibc]") {
  using Events = std::vector<std::string>;
  EventLog log;
  SingleOpModeRobot robot;
  auto logger = [&log](std::string tag) {
    return [tag, &log](std::string_view name, wpi::OpMode&) {
      log.Add(std::format("{}:{}", tag, name));
    };
  };

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  // Selected but not started: no immediate call; delivered once the opmode
  // starts
  SelectTeleop(false);
  wpi::sim::StepTiming(PERIOD);
  robot.AddOpModeStartListener(logger("selected"), true);
  CHECK(log.Get().empty());

  SelectTeleop(true);
  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"selected:MockOpMode"});

  // Already started: notifyImmediately fires during registration; the default
  // does not
  log.Clear();
  robot.AddOpModeStartListener(logger("immediate"), true);
  robot.AddOpModeStartListener(logger("default"));
  CHECK(log.Get() == Events{"immediate:MockOpMode"});

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest,
                 "OpModeRobotTest StartListenerNotifyImmediatelyInsideStart",
                 "[wpilibc]") {
  using Events = std::vector<std::string>;
  EventLog log;
  MockRobot robot;

  class RegisterInStartOpMode : public wpi::OpMode {
   public:
    RegisterInStartOpMode(wpi::OpModeRobotBase& r, EventLog& l)
        : m_robot{r}, m_log{l} {}

    void Start() override {
      m_log.Add("start:begin");
      m_robot.AddOpModeStartListener(
          [this](std::string_view name, wpi::OpMode&) {
            m_log.Add(std::format("listener:{}", name));
          },
          true);
      m_log.Add("start:end");
    }

   private:
    wpi::OpModeRobotBase& m_robot;
    EventLog& m_log;
  };

  robot.AddOpModeFactory(wpi::RobotMode::TELEOPERATED, "MockOpMode", [&] {
    return std::make_unique<RegisterInStartOpMode>(robot, log);
  });
  robot.PublishOpModes();

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  SelectTeleop(true);
  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"start:begin", "start:end", "listener:MockOpMode"});

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest,
                 "OpModeRobotTest "
                 "SelectListenerNotifyImmediatelyDuringExtraDisabledPeriodic",
                 "[wpilibc]") {
  using Events = std::vector<std::string>;
  EventLog log;
  MockRobot robot;

  class RegisterInDisabledPeriodicOpMode : public wpi::OpMode {
   public:
    RegisterInDisabledPeriodicOpMode(wpi::OpModeRobotBase& r, EventLog& l)
        : m_robot{r}, m_log{l} {}

    void DisabledPeriodic() override {
      m_log.Add("disabledPeriodic:begin");
      m_robot.AddOpModeSelectListener(
          [this](std::string_view name, wpi::OpMode&) {
            m_log.Add(std::format("listener:{}", name));
          },
          true);
      m_log.Add("disabledPeriodic:end");
    }

   private:
    wpi::OpModeRobotBase& m_robot;
    EventLog& m_log;
  };

  robot.AddOpModeFactory(wpi::RobotMode::TELEOPERATED, "MockOpMode", [&] {
    return std::make_unique<RegisterInDisabledPeriodicOpMode>(robot, log);
  });
  robot.PublishOpModes();

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  // Select while already enabled to trigger the extra DisabledPeriodic() call
  // before select listeners are dispatched.
  wpi::sim::DriverStationSim::SetDsAttached(true);
  wpi::sim::DriverStationSim::SetEnabled(true);
  wpi::sim::DriverStationSim::SetRobotMode(wpi::RobotMode::TELEOPERATED);
  wpi::sim::DriverStationSim::SetOpMode(GetOnlyOpModeId());
  wpi::sim::DriverStationSim::NotifyNewData();

  wpi::sim::StepTiming(PERIOD);
  CHECK(log.Get() == Events{"disabledPeriodic:begin", "disabledPeriodic:end",
                            "listener:MockOpMode"});

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(
    OpModeRobotTest,
    "OpModeRobotTest ListenerNotifyImmediatelyThrowsRemovesListener",
    "[wpilibc]") {
  EventLog log;
  SingleOpModeRobot robot;

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  SelectTeleop(false);
  wpi::sim::StepTiming(PERIOD);

  int selectCalls = 0;
  CHECK_THROWS_AS(robot.AddOpModeSelectListener(
                      [&](std::string_view name, wpi::OpMode&) {
                        if (++selectCalls == 1) {
                          throw std::runtime_error("select boom");
                        }
                        log.Add(std::format("select:{}", name));
                      },
                      true),
                  std::runtime_error);

  SelectTeleop(true);
  wpi::sim::StepTiming(PERIOD);

  int startCalls = 0;
  CHECK_THROWS_AS(robot.AddOpModeStartListener(
                      [&](std::string_view name, wpi::OpMode&) {
                        if (++startCalls == 1) {
                          throw std::runtime_error("start boom");
                        }
                        log.Add(std::format("start:{}", name));
                      },
                      true),
                  std::runtime_error);

  // Cycle disable and re-enable to construct and start a new opmode.
  SelectTeleop(false);
  wpi::sim::StepTiming(PERIOD);
  SelectTeleop(true);
  wpi::sim::StepTiming(PERIOD);

  CHECK(log.Get().empty());
  CHECK(selectCalls == 1);
  CHECK(startCalls == 1);

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest, "OpModeRobotTest OpModeCreatedWhileEnabled",
                 "[wpilibc]") {
  class OrderedRobot : public SingleOpModeRobot {
   public:
    std::atomic<uint32_t> m_periodicAtRobotPeriodic{0};
    std::atomic<uint32_t> m_periodicAtEnabledPeriodic{0};
    std::atomic<uint32_t> m_startAtEnabledPeriodic{0};
    void EnabledPeriodic() override {
      if (auto op = m_opMode.load()) {
        m_periodicAtEnabledPeriodic = op->m_periodicCount.load();
        m_startAtEnabledPeriodic = op->m_startCount.load();
      }
    }
    void RobotPeriodic() override {
      MockRobot::RobotPeriodic();
      if (auto op = m_opMode.load()) {
        m_periodicAtRobotPeriodic = op->m_periodicCount.load();
      }
    }
  } robot;

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  wpi::sim::DriverStationSim::SetDsAttached(true);
  wpi::sim::DriverStationSim::SetEnabled(true);
  wpi::sim::DriverStationSim::SetRobotMode(wpi::RobotMode::TELEOPERATED);
  wpi::sim::DriverStationSim::SetOpMode(GetOnlyOpModeId());
  wpi::sim::DriverStationSim::NotifyNewData();

  // Opmode gets one DisabledPeriodic call, then starts on the same loop; the
  // robot's disabled functions do not run
  wpi::sim::StepTiming(PERIOD);
  MockOpMode* opMode = robot.m_opMode.load();
  REQUIRE(opMode != nullptr);
  CHECK(opMode->m_disabledPeriodicCount.load() == 1u);
  CHECK(opMode->m_startCount.load() == 1u);
  CHECK(robot.m_periodicAtRobotPeriodic.load() == 1u);
  CHECK(robot.m_periodicAtEnabledPeriodic.load() == 0u);
  CHECK(robot.m_startAtEnabledPeriodic.load() == 1u);
  CHECK(robot.m_disabledStartCount.load() == 0u);
  CHECK(robot.m_disabledPeriodicCount.load() == 0u);
  CHECK(robot.m_disabledEndCount.load() == 0u);

  // No further DisabledPeriodic calls while enabled; preserve loop ordering.
  wpi::sim::StepTiming(PERIOD);
  CHECK(opMode->m_disabledPeriodicCount.load() == 1u);
  CHECK(robot.m_periodicAtRobotPeriodic.load() == 2u);
  CHECK(robot.m_periodicAtEnabledPeriodic.load() == 1u);
  CHECK(robot.m_startAtEnabledPeriodic.load() == 1u);

  robot.EndCompetition();
  robotThread.join();
}

TEST_CASE_METHOD(OpModeRobotTest,
                 "OpModeRobotTest TeleopCreatedWhileEnabledAfterAutoWithFms",
                 "[wpilibc]") {
  // Under FMS the teleoperated opmode is selected while the robot stays enabled
  // after auto ends
  struct AutoTeleopRobot : public MockRobot {
    std::atomic<MockOpMode*> m_auto{nullptr};
    std::atomic<MockOpMode*> m_teleop{nullptr};

    AutoTeleopRobot() {
      AddOpModeFactory(wpi::RobotMode::AUTONOMOUS, "Auto", [this] {
        auto opMode = std::make_unique<MockOpMode>();
        m_auto = opMode.get();
        return opMode;
      });
      AddOpModeFactory(wpi::RobotMode::TELEOPERATED, "Teleop", [this] {
        auto opMode = std::make_unique<MockOpMode>();
        m_teleop = opMode.get();
        return opMode;
      });
      PublishOpModes();
    }
  };
  AutoTeleopRobot robot;

  int64_t autoId = -1;
  int64_t teleopId = -1;
  for (auto& option : wpi::sim::DriverStationSim::GetOpModeOptions()) {
    auto name = wpi::util::to_string_view(&option.name);
    if (name == "Auto") {
      autoId = option.id;
    } else if (name == "Teleop") {
      teleopId = option.id;
    }
  }
  REQUIRE(autoId != -1);
  REQUIRE(teleopId != -1);

  std::thread robotThread{[&] { robot.StartCompetition(); }};
  wpi::sim::WaitForProgramStart();

  wpi::sim::DriverStationSim::SetDsAttached(true);
  wpi::sim::DriverStationSim::SetFmsAttached(true);
  wpi::sim::DriverStationSim::SetEnabled(false);
  wpi::sim::DriverStationSim::SetRobotMode(wpi::RobotMode::AUTONOMOUS);
  wpi::sim::DriverStationSim::SetOpMode(autoId);
  wpi::sim::DriverStationSim::NotifyNewData();
  wpi::sim::StepTiming(PERIOD);

  wpi::sim::DriverStationSim::SetEnabled(true);
  wpi::sim::DriverStationSim::NotifyNewData();
  wpi::sim::StepTiming(PERIOD);
  MockOpMode* autoOpMode = robot.m_auto.load();
  REQUIRE(autoOpMode != nullptr);
  CHECK(autoOpMode->m_startCount.load() == 1u);
  CHECK(robot.m_teleop.load() == nullptr);

  // Auto ends and teleop is selected without the robot ever being disabled
  wpi::sim::DriverStationSim::SetRobotMode(wpi::RobotMode::TELEOPERATED);
  wpi::sim::DriverStationSim::SetOpMode(teleopId);
  wpi::sim::DriverStationSim::NotifyNewData();
  wpi::sim::StepTiming(PERIOD);
  MockOpMode* teleopOpMode = robot.m_teleop.load();
  REQUIRE(teleopOpMode != nullptr);
  CHECK(teleopOpMode->m_disabledPeriodicCount.load() == 1u);
  CHECK(teleopOpMode->m_startCount.load() == 1u);
  // Only the single disabled loop before the first enable ran the robot's
  // DisabledPeriodic
  CHECK(robot.m_disabledPeriodicCount.load() == 1u);

  robot.EndCompetition();
  robotThread.join();
}
