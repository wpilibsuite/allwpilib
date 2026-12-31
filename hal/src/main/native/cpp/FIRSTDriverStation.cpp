// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <atomic>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstring>
#include <format>
#include <functional>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#pragma comment(lib, "ntdll.lib")
extern "C" NTSYSAPI BOOLEAN NTAPI RtlDllShutdownInProgress(void);
#endif

#include "wpi/hal/DashboardOpMode.hpp"
#include "wpi/hal/DriverStation.hpp"
#include "wpi/hal/UsageReporting.h"
#include "wpi/hal/cpp/MrcLibDs.hpp"
#include "wpi/hal/monotonic_clock.hpp"
#include "wpi/util/Synchronization.hpp"
#include "wpi/util/mutex.hpp"

static wpi::hal::MrcLibDs* mrcLibDs;

wpi::hal::MrcLibDs::~MrcLibDs() = default;

static void DefaultPrintErrorImpl(const struct WPI_String* line) {
  if (line && line->str) {
    std::fwrite(line->str, line->len, 1, stderr);
  }
}

static std::atomic<void (*)(const struct WPI_String* line)> gPrintErrorImpl{
    DefaultPrintErrorImpl};

namespace {
struct ErrorReportingState {
  static constexpr int KEEP_MSGS = 5;
  wpi::util::mutex mutex;
  std::string prevMsg[KEEP_MSGS];
  std::chrono::time_point<wpi::hal::monotonic_clock> prevMsgTime[KEEP_MSGS];
  bool initialized = false;
};

ErrorReportingState& GetErrorReportingState() {
  static ErrorReportingState state;
  return state;
}

// Negative values reject registry access during and after static teardown.
constexpr int SHUTDOWN_CALLBACKS_DESTROYED = INT_MIN / 2;
constinit std::atomic_int shutdownCallbacksActive{0};

class ShutdownCallbacksGuard {
 public:
  ShutdownCallbacksGuard()
      : m_active{shutdownCallbacksActive.fetch_add(1) >= 0} {}

  ~ShutdownCallbacksGuard() {
    if (shutdownCallbacksActive.fetch_sub(1) < 0) {
      shutdownCallbacksActive.notify_all();
    }
  }

  explicit operator bool() const { return m_active; }

 private:
  bool m_active;
};

struct DriverStationShutdownCallbacks {
  ~DriverStationShutdownCallbacks() {
    shutdownCallbacksActive.fetch_add(SHUTDOWN_CALLBACKS_DESTROYED);
#ifdef _WIN32
    // DLL cleanup can run after other threads have been terminated with an
    // access guard still active.
    if (RtlDllShutdownInProgress()) {
      return;
    }
#endif
    for (;;) {
      int active = shutdownCallbacksActive.load();
      if (active == SHUTDOWN_CALLBACKS_DESTROYED) {
        break;
      }
      shutdownCallbacksActive.wait(active);
    }
  }

  wpi::util::mutex mutex;
  std::vector<std::function<void()>> callbacks;
  bool shutdown = false;
};

DriverStationShutdownCallbacks& GetDriverStationShutdownCallbacks() {
  static DriverStationShutdownCallbacks callbacks;
  return callbacks;
}

struct DriverStationShutdown {
  ~DriverStationShutdown() { wpi::hal::ShutdownDriverStation(); }
};
}  // namespace

namespace wpi::hal {
int32_t SendError(bool isError, int32_t errorCode, std::string_view details,
                  std::string_view location, std::string_view callStack,
                  bool printMsg) {
  WPI_String detailsWpiStr = wpi::util::make_string(details);
  WPI_String locationWpiStr = wpi::util::make_string(location);
  WPI_String callStackWpiStr = wpi::util::make_string(callStack);
  // MSVC /EHsc assumes extern "C" calls cannot throw. Keep handler exceptions
  // on the C++ path so callers retain their stack-unwinding cleanup.
  return mrcLibDs->sendError(isError, errorCode, &detailsWpiStr,
                             &locationWpiStr, &callStackWpiStr, printMsg);
}

void InitializeErrorReporting() {
  GetErrorReportingState();
}

void RegisterDriverStationShutdownCallback(std::function<void()> callback) {
  {
    ShutdownCallbacksGuard guard;
    if (guard) {
      auto& state = GetDriverStationShutdownCallbacks();
      std::scoped_lock lock{state.mutex};
      if (!state.shutdown) {
        state.callbacks.emplace_back(std::move(callback));
        return;
      }
    }
  }
  callback();
}

void ShutdownDriverStation() {
  std::vector<std::function<void()>> callbacks;
  {
    ShutdownCallbacksGuard guard;
    if (!guard) {
      return;
    }
    auto& state = GetDriverStationShutdownCallbacks();
    std::scoped_lock lock{state.mutex};
    state.shutdown = true;
    callbacks = state.callbacks;
  }
  for (auto& callback : callbacks) {
    callback();
  }
}

int32_t DefaultSendErrorImpl(bool isError, int32_t errorCode,
                             const struct WPI_String* details,
                             const struct WPI_String* location,
                             const struct WPI_String* callStack, bool printMsg,
                             wpi::hal::BackendPrintFunction& backendWriteFunc) {
  auto detailsView = wpi::util::to_string_view(details);
  auto locationView = wpi::util::to_string_view(location);
  auto callStackView = wpi::util::to_string_view(callStack);
  // Avoid flooding console by keeping track of previous 5 error
  // messages and only printing again if they're longer than 1 second old.
  auto& [msgMutex, prevMsg, prevMsgTime, initialized] =
      GetErrorReportingState();
  constexpr int KEEP_MSGS = ErrorReportingState::KEEP_MSGS;
  std::scoped_lock lock(msgMutex);
  if (!initialized) {
    for (int i = 0; i < KEEP_MSGS; i++) {
      prevMsgTime[i] = monotonic_clock::now() - std::chrono::seconds(2);
    }
    initialized = true;
  }

  auto curTime = monotonic_clock::now();
  int i;
  for (i = 0; i < KEEP_MSGS; ++i) {
    if (prevMsg[i] == detailsView) {
      break;
    }
  }
  int retval = 0;
  if (i == KEEP_MSGS || (curTime - prevMsgTime[i]) >= std::chrono::seconds(1)) {
    if (backendWriteFunc) {
      retval = backendWriteFunc(isError, errorCode, details, location,
                                callStack, &printMsg);
    }

    if (printMsg) {
      std::vector<char> buf;
      if (!locationView.empty() && locationView[0] != '\0') {
        std::format_to(std::back_inserter(buf),
                       "{} at {}: ", isError ? "Error" : "Warning",
                       locationView);
      }
      std::format_to(std::back_inserter(buf), "{}\n", detailsView);
      if (!callStackView.empty() && callStackView[0] != '\0') {
        std::format_to(std::back_inserter(buf), "{}\n", callStackView);
      }
      auto printError = gPrintErrorImpl.load();
      struct WPI_String line = {buf.data(), buf.size()};
      printError(&line);
    }
    if (i == KEEP_MSGS) {
      // replace the oldest one
      i = 0;
      auto first = prevMsgTime[0];
      for (int j = 1; j < KEEP_MSGS; ++j) {
        if (prevMsgTime[j] < first) {
          first = prevMsgTime[j];
          i = j;
        }
      }
      prevMsg[i] = detailsView;
    }
    prevMsgTime[i] = curTime;
  }
  return retval;
}
}  // namespace wpi::hal

extern "C" {

void HAL_SetPrintErrorImpl(void (*func)(const struct WPI_String* line)) {
  gPrintErrorImpl.store(func ? func : DefaultPrintErrorImpl);
}

int32_t HAL_SendError(HAL_Bool isError, int32_t errorCode,
                      const struct WPI_String* details,
                      const struct WPI_String* location,
                      const struct WPI_String* callStack, HAL_Bool printMsg) {
  return mrcLibDs->sendError(isError, errorCode, details, location, callStack,
                             printMsg);
}

int32_t HAL_SendConsoleLine(const struct WPI_String* line) {
  return mrcLibDs->sendConsoleLine(line);
}

int32_t HAL_SendProgramCrash(const struct WPI_String* details,
                             const struct WPI_String* location,
                             const struct WPI_String* callStack) {
  return mrcLibDs->sendProgramCrash(details, location, callStack);
}

int32_t HAL_GetControlWord(HAL_ControlWord* controlWord) {
  return mrcLibDs->getControlWord(controlWord);
}

int32_t HAL_GetUncachedControlWord(HAL_ControlWord* controlWord) {
  return mrcLibDs->getUncachedControlWord(controlWord);
}

int32_t HAL_SetOpModeOptions(const struct HAL_OpModeOption* options,
                             int32_t count) {
  return mrcLibDs->setOpModeOptions(options, count);
}

int32_t HAL_GetJoystickAxes(int32_t joystickNum, HAL_JoystickAxes* axes) {
  return mrcLibDs->getJoystickAxes(joystickNum, axes);
}

int32_t HAL_GetJoystickPOVs(int32_t joystickNum, HAL_JoystickPOVs* povs) {
  return mrcLibDs->getJoystickPOVs(joystickNum, povs);
}

int32_t HAL_GetJoystickButtons(int32_t joystickNum,
                               HAL_JoystickButtons* buttons) {
  return mrcLibDs->getJoystickButtons(joystickNum, buttons);
}

int32_t HAL_GetJoystickTouchpads(int32_t joystickNum,
                                 HAL_JoystickTouchpads* touchpads) {
  return mrcLibDs->getJoystickTouchpads(joystickNum, touchpads);
}

void HAL_GetAllJoystickData(int32_t joystickNum, HAL_JoystickAxes* axes,
                            HAL_JoystickPOVs* povs,
                            HAL_JoystickButtons* buttons,
                            HAL_JoystickTouchpads* touchpads) {
  mrcLibDs->getAllJoystickData(joystickNum, axes, povs, buttons, touchpads);
}

int32_t HAL_GetJoystickDescriptor(int32_t joystickNum,
                                  HAL_JoystickDescriptor* desc) {
  return mrcLibDs->getJoystickDescriptor(joystickNum, desc);
}

int32_t HAL_GetMatchInfo(HAL_MatchInfo* info) {
  return mrcLibDs->getMatchInfo(info);
}

HAL_AllianceStationID HAL_GetAllianceStation(int32_t* status) {
  HAL_AllianceStationID allianceStation;
  *status = mrcLibDs->getAllianceStation(&allianceStation);
  return allianceStation;
}

HAL_Bool HAL_GetJoystickIsGamepad(int32_t joystickNum) {
  HAL_JoystickDescriptor joystickDesc;
  int32_t status = mrcLibDs->getJoystickDescriptor(joystickNum, &joystickDesc);
  if (status == 0) {
    return joystickDesc.isGamepad != 0;
  }
  return false;
}

int32_t HAL_GetJoystickGamepadType(int32_t joystickNum) {
  HAL_JoystickDescriptor joystickDesc;
  int32_t status = mrcLibDs->getJoystickDescriptor(joystickNum, &joystickDesc);
  if (status == 0) {
    return joystickDesc.gamepadType;
  }
  return -1;
}

int32_t HAL_GetGameData(HAL_GameData* gameData) {
  return mrcLibDs->getGameData(gameData);
}

int32_t HAL_GetJoystickSupportedOutputs(int32_t joystickNum) {
  HAL_JoystickDescriptor joystickDesc;
  int32_t status = mrcLibDs->getJoystickDescriptor(joystickNum, &joystickDesc);
  if (status == 0) {
    return joystickDesc.supportedOutputs;
  }
  return -1;
}

void HAL_GetJoystickName(struct WPI_String* name, int32_t joystickNum) {
  HAL_JoystickDescriptor joystickDesc;
  const char* cName =
      mrcLibDs->getJoystickDescriptor(joystickNum, &joystickDesc) == 0
          ? joystickDesc.name
          : "";
  auto len = std::strlen(cName);
  auto write = WPI_AllocateString(name, len);
  std::memcpy(write, cName, len);
}

int32_t HAL_SetJoystickRumble(int32_t joystickNum, int32_t leftRumble,
                              int32_t rightRumble, int32_t leftTriggerRumble,
                              int32_t rightTriggerRumble) {
  return mrcLibDs->setJoystickRumble(joystickNum, leftRumble, rightRumble,
                                     leftTriggerRumble, rightTriggerRumble);
}

int32_t HAL_SetJoystickLeds(int32_t joystickNum, int32_t leds) {
  return mrcLibDs->setJoystickLeds(joystickNum, leds);
}

double HAL_GetMatchTime(int32_t* status) {
  double matchTime;
  *status = mrcLibDs->getMatchTime(&matchTime);
  if (*status != 0) {
    return -1.0;
  }
  return matchTime;
}

void HAL_ObserveUserProgramStarting(void) {
  mrcLibDs->observeUserProgramStarting();
}

void HAL_ObserveUserProgram(HAL_ControlWord word) {
  mrcLibDs->observeUserProgram(word);
}

HAL_Bool HAL_RefreshDSData(void) {
  bool wasRefreshed;
  if (mrcLibDs->refreshDSData(&wasRefreshed) < 0) {
    return false;
  }
  return wasRefreshed;
}

void HAL_ProvideNewDataEventHandle(WPI_EventHandle handle) {
  mrcLibDs->provideNewDataEventHandle(handle);
}

void HAL_RemoveNewDataEventHandle(WPI_EventHandle handle) {
  mrcLibDs->removeNewDataEventHandle(handle);
}

HAL_Bool HAL_GetOutputsEnabled(void) {
  bool outputsEnabled;
  if (mrcLibDs->getOutputsEnabled(&outputsEnabled) < 0) {
    return false;
  }
  return outputsEnabled;
}

HAL_Bool HAL_GetSystemTimeValid(int32_t* status) {
  bool systemTimeValid;
  *status = mrcLibDs->getSystemTimeValid(&systemTimeValid);
  return systemTimeValid;
}

void HAL_WriteDisplayAnsi(const struct WPI_String* data) {
  mrcLibDs->writeDisplayAnsi(data);
}

void HAL_ReportUsage(const struct WPI_String* resource,
                     const struct WPI_String* data) {
  mrcLibDs->reportUsage(resource, data);
}

int32_t HAL_PublishCanVersion(uint8_t busId, uint32_t deviceId,
                              const struct WPI_String* name,
                              const struct WPI_String* version) {
  return mrcLibDs->publishCanVersion(busId, deviceId, name, version);
}

int32_t HAL_PublishVersion(const struct WPI_String* name,
                           const struct WPI_String* version) {
  return mrcLibDs->publishVersion(name, version);
}

int32_t HAL_PublishWpilibVersion(const struct WPI_String* version) {
  return mrcLibDs->publishWpilibVersion(version);
}

}  // extern "C"

namespace wpi::hal {
void InitializeDriverStation() {
  ShutdownCallbacksGuard guard;
  if (!guard) {
    return;
  }
  InitializeDashboardOpMode();
  mrcLibDs = wpi::hal::GetDefaultDriverStationImpl();
  // Register teardown after the backend and callback storage so callbacks run
  // while both are still alive, regardless of when a reporter was constructed.
  GetDriverStationShutdownCallbacks();
  static DriverStationShutdown shutdown;
}

void ForceDsInstance(MrcLibDs* ds) {
  mrcLibDs = ds;
}

void WaitForInitialPacket() {
  wpi::util::Event waitForInitEvent;
  mrcLibDs->provideNewDataEventHandle(waitForInitEvent.GetHandle());
  bool timed_out = false;
  wpi::util::WaitForObject(waitForInitEvent.GetHandle(), 0.1, &timed_out);
  // Don't care what the result is, just want to give it a chance.
  mrcLibDs->removeNewDataEventHandle(waitForInitEvent.GetHandle());
}
}  // namespace wpi::hal
