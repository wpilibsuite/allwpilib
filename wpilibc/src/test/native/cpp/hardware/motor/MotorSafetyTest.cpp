// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/motor/MotorSafety.hpp"

#include <stdint.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <semaphore>
#include <string>
#include <thread>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "wpi/drive/DifferentialDrive.hpp"
#include "wpi/drive/MecanumDrive.hpp"
#include "wpi/hal/cpp/MrcLibDs.hpp"
#include "wpi/simulation/DriverStationSim.hpp"
#include "wpi/util/detail/WaitSignal.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi::impl {
void ResetMotorSafety();
}  // namespace wpi::impl

namespace {

class MockMotorSafety : public wpi::MotorSafety {
 protected:
  void StopMotor() override {}
  std::string GetDescription() const override { return "MockMotorSafety"; }
};

// Forwards to the default sim driver station, recording when the motor safety
// thread registers and removes its new data event handle.
class RecordingDs : public wpi::hal::MrcLibDs {
 public:
  explicit RecordingDs(wpi::hal::MrcLibDs* ds) : m_ds{ds} {}

  bool WaitForProvided() {
    std::unique_lock lock{m_mutex};
    return m_cond.wait_for(lock, std::chrono::seconds{30},
                           [this] { return m_provided; });
  }

  std::binary_semaphore finishRemoval{0};
  std::atomic<bool> removalTimedOut{false};

  bool IsRemoved() {
    std::scoped_lock lock{m_mutex};
    return m_removed;
  }

  bool WaitForRemoved() {
    std::unique_lock lock{m_mutex};
    return m_cond.wait_for(lock, std::chrono::seconds{30},
                           [this] { return m_removed; });
  }

  int32_t sendError(bool isError, int32_t errorCode,
                    const struct WPI_String* details,
                    const struct WPI_String* location,
                    const struct WPI_String* callStack,
                    bool printMsg) override {
    return m_ds->sendError(isError, errorCode, details, location, callStack,
                           printMsg);
  }
  int32_t sendConsoleLine(const struct WPI_String* line) override {
    return m_ds->sendConsoleLine(line);
  }
  int32_t sendProgramCrash(const struct WPI_String* details,
                           const struct WPI_String* location,
                           const struct WPI_String* callStack) override {
    return m_ds->sendProgramCrash(details, location, callStack);
  }
  int32_t getControlWord(HAL_ControlWord* controlWord) override {
    return m_ds->getControlWord(controlWord);
  }
  int32_t getUncachedControlWord(HAL_ControlWord* controlWord) override {
    return m_ds->getUncachedControlWord(controlWord);
  }
  int32_t setOpModeOptions(const struct HAL_OpModeOption* options,
                           int32_t count) override {
    return m_ds->setOpModeOptions(options, count);
  }
  int32_t getAllianceStation(HAL_AllianceStationID* allianceStation) override {
    return m_ds->getAllianceStation(allianceStation);
  }
  int32_t getJoystickAxes(int32_t joystickNum,
                          HAL_JoystickAxes* axes) override {
    return m_ds->getJoystickAxes(joystickNum, axes);
  }
  int32_t getJoystickPOVs(int32_t joystickNum,
                          HAL_JoystickPOVs* povs) override {
    return m_ds->getJoystickPOVs(joystickNum, povs);
  }
  int32_t getJoystickButtons(int32_t joystickNum,
                             HAL_JoystickButtons* buttons) override {
    return m_ds->getJoystickButtons(joystickNum, buttons);
  }
  int32_t getJoystickTouchpads(int32_t joystickNum,
                               HAL_JoystickTouchpads* touchpads) override {
    return m_ds->getJoystickTouchpads(joystickNum, touchpads);
  }
  int32_t getAllJoystickData(int32_t joystickNum, HAL_JoystickAxes* axes,
                             HAL_JoystickPOVs* povs,
                             HAL_JoystickButtons* buttons,
                             HAL_JoystickTouchpads* touchpads) override {
    return m_ds->getAllJoystickData(joystickNum, axes, povs, buttons,
                                    touchpads);
  }
  int32_t getJoystickDescriptor(int32_t joystickNum,
                                HAL_JoystickDescriptor* desc) override {
    return m_ds->getJoystickDescriptor(joystickNum, desc);
  }
  int32_t getGameData(HAL_GameData* gameData) override {
    return m_ds->getGameData(gameData);
  }
  int32_t setJoystickRumble(int32_t joystickNum, int32_t leftRumble,
                            int32_t rightRumble, int32_t leftTriggerRumble,
                            int32_t rightTriggerRumble) override {
    return m_ds->setJoystickRumble(joystickNum, leftRumble, rightRumble,
                                   leftTriggerRumble, rightTriggerRumble);
  }
  int32_t setJoystickLeds(int32_t joystickNum, int32_t leds) override {
    return m_ds->setJoystickLeds(joystickNum, leds);
  }
  int32_t getMatchTime(double* matchTime) override {
    return m_ds->getMatchTime(matchTime);
  }
  int32_t getMatchInfo(HAL_MatchInfo* info) override {
    return m_ds->getMatchInfo(info);
  }
  int32_t getOutputsEnabled(bool* outputsEnabled) override {
    return m_ds->getOutputsEnabled(outputsEnabled);
  }
  int32_t refreshDSData(bool* wasRefreshed) override {
    return m_ds->refreshDSData(wasRefreshed);
  }
  void provideNewDataEventHandle(WPI_EventHandle handle) override {
    m_ds->provideNewDataEventHandle(handle);
    std::scoped_lock lock{m_mutex};
    m_provided = true;
    m_cond.notify_all();
  }
  void removeNewDataEventHandle(WPI_EventHandle handle) override {
    // Finish cleanup even if the join skips SignalWait().
    removalTimedOut = !finishRemoval.try_acquire_for(std::chrono::seconds{30});
    m_ds->removeNewDataEventHandle(handle);
    std::scoped_lock lock{m_mutex};
    m_removed = true;
    m_cond.notify_all();
  }
  int32_t observeUserProgramStarting() override {
    return m_ds->observeUserProgramStarting();
  }
  int32_t observeUserProgram(HAL_ControlWord controlWord) override {
    return m_ds->observeUserProgram(controlWord);
  }
  int32_t getSystemTimeValid(bool* systemTimeValid) override {
    return m_ds->getSystemTimeValid(systemTimeValid);
  }
  int32_t writeDisplayAnsi(const struct WPI_String* line) override {
    return m_ds->writeDisplayAnsi(line);
  }
  void reportUsage(const struct WPI_String* resource,
                   const struct WPI_String* data) override {
    m_ds->reportUsage(resource, data);
  }
  int32_t publishCanVersion(uint8_t busId, uint32_t deviceId,
                            const struct WPI_String* name,
                            const struct WPI_String* version) override {
    return m_ds->publishCanVersion(busId, deviceId, name, version);
  }
  int32_t publishVersion(const struct WPI_String* name,
                         const struct WPI_String* version) override {
    return m_ds->publishVersion(name, version);
  }
  int32_t publishWpilibVersion(const struct WPI_String* version) override {
    return m_ds->publishWpilibVersion(version);
  }

 private:
  wpi::hal::MrcLibDs* m_ds;
  wpi::util::mutex m_mutex;
  std::condition_variable_any m_cond;
  bool m_provided = false;
  bool m_removed = false;
};

}  // namespace

TEST_CASE("MotorSafetyTest DriveDestructionWaitsForStopMotor", "[wpilibc]") {
  using namespace std::chrono_literals;
  using DS = wpi::sim::DriverStationSim;
  wpi::impl::ResetMotorSafety();
  DS::ResetData();
  DS::SetDsAttached(true);
  DS::SetEnabled(true);
  DS::NotifyNewData();
  DS::SetSendError(false);

  // The drive owns the only copy of the first setter. Detect its destruction
  // while the last setter is still executing in StopMotor().
  std::promise<void> released;
  auto firstReleased = released.get_future();
  std::shared_ptr<void> token{nullptr, [&](void*) { released.set_value(); }};
  auto first = [token = std::move(token)](double) {};
  std::unique_ptr<wpi::MotorSafety> drive;
  std::thread destroyer;
  std::promise<void> destroying;
  auto destroyStarted = destroying.get_future();
  bool releasedDuringStop = false;
  auto last = [&](double) {
    // Start destruction here so error reporting before StopMotor() isn't timed.
    destroyer = std::thread{[&] {
      drive->SetSafetyEnabled(false);
      destroying.set_value();
      drive.reset();
    }};
    destroyStarted.wait();
    releasedDuringStop =
        firstReleased.wait_for(100ms) == std::future_status::ready;
  };

  SECTION("MecanumDrive") {
    drive = std::make_unique<wpi::MecanumDrive>(
        std::move(first), [](double) {}, [](double) {}, std::ref(last));
  }
  SECTION("DifferentialDrive") {
    drive = std::make_unique<wpi::DifferentialDrive>(std::move(first),
                                                     std::ref(last));
  }
  drive->SetExpiration(-1_s);
  drive->Feed();
  wpi::MotorSafety::CheckMotors();
  if (destroyer.joinable()) {
    destroyer.join();
  }

  DS::SetSendError(true);
  DS::ResetData();
  DS::NotifyNewData();
  REQUIRE_FALSE(drive);
  CHECK_FALSE(releasedDuringStop);
  CHECK(firstReleased.wait_for(0s) == std::future_status::ready);
}

TEST_CASE("MotorSafetyTest ResetJoinsThread", "[wpilibc]") {
  // Make sure no motor safety thread is using the driver station while it's
  // swapped out
  wpi::impl::ResetMotorSafety();
  RecordingDs ds{wpi::hal::GetDefaultDriverStationImpl()};
  wpi::hal::ForceDsInstance(&ds);

  bool provided;
  {
    MockMotorSafety motor;
    provided = ds.WaitForProvided();
  }

  // Let the worker finish only when reset enters the native join.
  bool joined = wpi::util::detail::ObserveWait(ds.finishRemoval,
                                               wpi::impl::ResetMotorSafety);
  bool removedOnReturn = ds.IsRemoved();
  // A detached worker must finish using ds before we restore the default.
  bool removed = ds.WaitForRemoved();
  wpi::hal::ForceDsInstance(wpi::hal::GetDefaultDriverStationImpl());

  CHECK(provided);
  CHECK(joined);
  CHECK_FALSE(ds.removalTimedOut.load());
  CHECK(removedOnReturn);
  CHECK(removed);
}
