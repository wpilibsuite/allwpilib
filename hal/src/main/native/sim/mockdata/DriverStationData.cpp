// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/simulation/DriverStationData.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "DriverStationDataInternal.hpp"
#include "wpi/hal/DashboardOpMode.hpp"
#include "wpi/hal/DriverStationTypes.h"
#include "wpi/util/string.hpp"

using namespace wpi::hal;

// Copy pointer-backed callback arguments before unlocking. A nested setter
// can change the stored data before the remaining callbacks have run.
template <typename Registry, typename Data, typename... Args>
static void NotifyData(std::unique_lock<wpi::util::spinlock>& lock,
                       const Registry& callbacks, Data value, Args... args) {
  auto notify = callbacks.Snapshot();
  lock.unlock();
  notify(args..., &value);
}

namespace wpi::hal::init {
void InitializeDriverStationData() {
  wpi::hal::InitializeDashboardOpMode();
  static DriverStationData dsd;
  ::wpi::hal::SimDriverStationData = &dsd;
}
}  // namespace wpi::hal::init

DriverStationData* wpi::hal::SimDriverStationData;

DriverStationData::DriverStationData()
    : m_opModeOptions(std::make_shared<OpModeOptions>()) {
  ResetData();
}

DriverStationData::OpModeOptions::~OpModeOptions() {
  for (auto& option : values) {
    WPI_FreeString(&option.name);
    WPI_FreeString(&option.group);
    WPI_FreeString(&option.description);
  }
}

void DriverStationData::ResetData() {
  enabled.Reset(false);
  robotMode.Reset(HAL_ROBOT_MODE_UNKNOWN);
  eStop.Reset(false);
  fmsAttached.Reset(false);
  dsAttached.Reset(false);
  allianceStationId.Reset(static_cast<HAL_AllianceStationID>(0));
  matchTime.Reset(-1.0);
  opMode.Reset(0);

  // Reset may wait for an active listener to finish reading these fields.
  m_joystickAxesCallbacks.Reset();
  m_joystickPOVsCallbacks.Reset();
  m_joystickButtonsCallbacks.Reset();
  m_joystickLedsCallbacks.Reset();
  m_joystickRumblesCallbacks.Reset();
  m_joystickDescriptorCallbacks.Reset();
  {
    std::scoped_lock lock(m_joystickDataMutex);
    for (int i = 0; i < NUM_JOYSTICKS; i++) {
      m_joystickData[i].axes = HAL_JoystickAxes{};
      m_joystickData[i].povs = HAL_JoystickPOVs{};
      m_joystickData[i].buttons = HAL_JoystickButtons{};
      m_joystickData[i].descriptor = HAL_JoystickDescriptor{};
      m_joystickData[i].touchpads = HAL_JoystickTouchpads{};
      m_joystickData[i].outputs.leds = 0;
      m_joystickData[i].outputs.leftRumble = 0;
      m_joystickData[i].outputs.rightRumble = 0;
      m_joystickData[i].outputs.leftTriggerRumble = 0;
      m_joystickData[i].outputs.rightTriggerRumble = 0;
      m_joystickData[i].descriptor.gamepadType = 0;
      m_joystickData[i].descriptor.isGamepad = 0;
      m_joystickData[i].descriptor.supportedOutputs = 0;
      m_joystickData[i].descriptor.name[0] = '\0';
    }
  }
  m_matchInfoCallbacks.Reset();
  {
    std::scoped_lock lock(m_matchInfoMutex);
    m_matchInfo = HAL_MatchInfo{};
  }
  m_opModeOptionsCallbacks.Reset();
  m_newDataCallbacks.Reset();
  wpi::hal::SetDashboardOpModeOptions({});
}

void DriverStationData::SetOpModeOptions(
    std::span<const HAL_OpModeOption> options) {
  auto next = std::make_shared<OpModeOptions>();
  next->values.reserve(options.size());
  for (const auto& option : options) {
    if (option.id == 0) {
      continue;
    }
    next->values.emplace_back(
        HAL_OpModeOption{static_cast<int64_t>(option.id),
                         wpi::util::copy_wpi_string(option.name),
                         wpi::util::copy_wpi_string(option.group),
                         wpi::util::copy_wpi_string(option.description),
                         option.textColor, option.backgroundColor});
  }
  std::unique_lock lock{m_opModeMutex};
  m_opModeOptions = next;
  wpi::hal::SetDashboardOpModeOptions(options);
  auto notify = m_opModeOptionsCallbacks.Snapshot();
  lock.unlock();
  notify(next->values.data(), next->values.size());
}

int32_t DriverStationData::RegisterOpModeOptionsCallback(
    HAL_OpModeOptionsCallback callback, void* param, HAL_Bool initialNotify) {
  std::unique_lock lock(m_opModeMutex);
  int32_t uid = m_opModeOptionsCallbacks.Register(callback, param);
  if (initialNotify) {
    auto options = m_opModeOptions;
    lock.unlock();
    m_opModeOptionsCallbacks.InvokeOne(uid, options->values.data(),
                                       options->values.size());
  }
  return uid;
}

void DriverStationData::CancelOpModeOptionsCallback(int32_t uid) {
  m_opModeOptionsCallbacks.Cancel(uid);
}

HAL_OpModeOption* DriverStationData::GetOpModeOptions(int32_t* len) {
  std::scoped_lock lock(m_opModeMutex);
  *len = 0;
  if (m_opModeOptions->values.empty()) {
    return nullptr;
  }

  auto options = static_cast<HAL_OpModeOption*>(
      std::malloc(sizeof(HAL_OpModeOption) * m_opModeOptions->values.size()));
  std::copy(m_opModeOptions->values.begin(), m_opModeOptions->values.end(),
            options);
  *len = m_opModeOptions->values.size();
  for (auto&& option : std::span{options, m_opModeOptions->values.size()}) {
    option.name = wpi::util::copy_wpi_string(option.name);
    option.group = wpi::util::copy_wpi_string(option.group);
    option.description = wpi::util::copy_wpi_string(option.description);
  }
  return options;
}

#define DEFINE_CPPAPI_CALLBACKS(name, data, data2)                             \
  int32_t DriverStationData::RegisterJoystick##name##Callback(                 \
      int32_t joystickNum, HAL_Joystick##name##Callback callback, void* param, \
      HAL_Bool initialNotify) {                                                \
    if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS)                       \
      return 0;                                                                \
    std::unique_lock lock(m_joystickDataMutex);                                \
    int32_t uid = m_joystick##name##Callbacks.Register(callback, param);       \
    if (initialNotify) {                                                       \
      auto value = m_joystickData[joystickNum].data##data2;                    \
      lock.unlock();                                                           \
      m_joystick##name##Callbacks.InvokeOne(uid, joystickNum, &value);         \
    }                                                                          \
    return uid;                                                                \
  }                                                                            \
                                                                               \
  void DriverStationData::CancelJoystick##name##Callback(int32_t uid) {        \
    m_joystick##name##Callbacks.Cancel(uid);                                   \
  }

#define DEFINE_CPPAPI(name, data, data2)                                   \
  DEFINE_CPPAPI_CALLBACKS(name, data, data2)                               \
                                                                           \
  void DriverStationData::GetJoystick##name(int32_t joystickNum,           \
                                            HAL_Joystick##name* d) {       \
    if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS)                   \
      return;                                                              \
    std::scoped_lock lock(m_joystickDataMutex);                            \
    *d = m_joystickData[joystickNum].data##data2;                          \
  }                                                                        \
                                                                           \
  void DriverStationData::SetJoystick##name(int32_t joystickNum,           \
                                            const HAL_Joystick##name* d) { \
    if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS)                   \
      return;                                                              \
    std::unique_lock lock(m_joystickDataMutex);                            \
    m_joystickData[joystickNum].data##data2 = *d;                          \
    NotifyData(lock, m_joystick##name##Callbacks, *d, joystickNum);        \
  }

DEFINE_CPPAPI(Axes, axes, )
DEFINE_CPPAPI(POVs, povs, )
DEFINE_CPPAPI(Buttons, buttons, )
DEFINE_CPPAPI(Touchpads, touchpads, )

DEFINE_CPPAPI_CALLBACKS(Descriptor, descriptor, )

void DriverStationData::GetJoystickDescriptor(
    int32_t joystickNum, HAL_JoystickDescriptor* descriptor) {
  if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS) {
    return;
  }
  std::scoped_lock lock(m_joystickDataMutex);
  *descriptor = m_joystickData[joystickNum].descriptor;
}

void DriverStationData::SetJoystickDescriptor(
    int32_t joystickNum, const HAL_JoystickDescriptor* descriptor) {
  if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[joystickNum].descriptor = *descriptor;
  // Always ensure name is null terminated
  m_joystickData[joystickNum].descriptor.name[255] = '\0';
  NotifyData(lock, m_joystickDescriptorCallbacks,
             m_joystickData[joystickNum].descriptor, joystickNum);
}

int32_t DriverStationData::RegisterJoystickLedsCallback(
    int32_t joystickNum, HAL_JoystickLedsCallback callback, void* param,
    HAL_Bool initialNotify) {
  if (joystickNum < 0 || joystickNum >= DriverStationData::NUM_JOYSTICKS) {
    return 0;
  }
  std::unique_lock lock(m_joystickDataMutex);
  int32_t uid = m_joystickLedsCallbacks.Register(callback, param);
  if (initialNotify) {
    auto leds = m_joystickData[joystickNum].outputs.leds;
    lock.unlock();
    m_joystickLedsCallbacks.InvokeOne(uid, joystickNum, leds);
  }
  return uid;
}

void DriverStationData::CancelJoystickLedsCallback(int32_t uid) {
  m_joystickLedsCallbacks.Cancel(uid);
}

void DriverStationData::GetJoystickLeds(int32_t joystickNum, int32_t* leds) {
  if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS) {
    return;
  }
  std::scoped_lock lock(m_joystickDataMutex);
  *leds = m_joystickData[joystickNum].outputs.leds;
}

void DriverStationData::SetJoystickLeds(int32_t joystickNum, int32_t leds) {
  if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[joystickNum].outputs.leds = leds;
  auto notify = m_joystickLedsCallbacks.Snapshot();
  lock.unlock();
  notify(joystickNum, leds);
}

int32_t DriverStationData::RegisterJoystickRumblesCallback(
    int32_t joystickNum, HAL_JoystickRumblesCallback callback, void* param,
    HAL_Bool initialNotify) {
  if (joystickNum < 0 || joystickNum >= DriverStationData::NUM_JOYSTICKS) {
    return 0;
  }
  std::unique_lock lock(m_joystickDataMutex);
  int32_t uid = m_joystickRumblesCallbacks.Register(callback, param);
  if (initialNotify) {
    auto outputs = m_joystickData[joystickNum].outputs;
    lock.unlock();
    m_joystickRumblesCallbacks.InvokeOne(
        uid, joystickNum, outputs.leftRumble, outputs.rightRumble,
        outputs.leftTriggerRumble, outputs.rightTriggerRumble);
  }
  return uid;
}

void DriverStationData::CancelJoystickRumblesCallback(int32_t uid) {
  m_joystickRumblesCallbacks.Cancel(uid);
}

void DriverStationData::GetJoystickRumbles(int32_t joystickNum,
                                           int32_t* leftRumble,
                                           int32_t* rightRumble,
                                           int32_t* leftTriggerRumble,
                                           int32_t* rightTriggerRumble) {
  if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS) {
    return;
  }
  std::scoped_lock lock(m_joystickDataMutex);
  const auto& outputs = m_joystickData[joystickNum].outputs;
  *leftRumble = outputs.leftRumble;
  *rightRumble = outputs.rightRumble;
  *leftTriggerRumble = outputs.leftTriggerRumble;
  *rightTriggerRumble = outputs.rightTriggerRumble;
}

void DriverStationData::SetJoystickRumbles(int32_t joystickNum,
                                           int32_t leftRumble,
                                           int32_t rightRumble,
                                           int32_t leftTriggerRumble,
                                           int32_t rightTriggerRumble) {
  if (joystickNum < 0 || joystickNum >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  auto& outputs = m_joystickData[joystickNum].outputs;
  outputs.leftRumble = leftRumble;
  outputs.rightRumble = rightRumble;
  outputs.leftTriggerRumble = leftTriggerRumble;
  outputs.rightTriggerRumble = rightTriggerRumble;
  auto notify = m_joystickRumblesCallbacks.Snapshot();
  lock.unlock();
  notify(joystickNum, leftRumble, rightRumble, leftTriggerRumble,
         rightTriggerRumble);
}

int32_t DriverStationData::RegisterMatchInfoCallback(
    HAL_MatchInfoCallback callback, void* param, HAL_Bool initialNotify) {
  std::unique_lock lock(m_matchInfoMutex);
  int32_t uid = m_matchInfoCallbacks.Register(callback, param);
  if (initialNotify) {
    auto value = m_matchInfo;
    lock.unlock();
    m_matchInfoCallbacks.InvokeOne(uid, &value);
  }
  return uid;
}

void DriverStationData::CancelMatchInfoCallback(int32_t uid) {
  m_matchInfoCallbacks.Cancel(uid);
}

void DriverStationData::GetMatchInfo(HAL_MatchInfo* info) {
  std::scoped_lock lock(m_matchInfoMutex);
  *info = m_matchInfo;
}

void DriverStationData::SetMatchInfo(const HAL_MatchInfo* info) {
  std::unique_lock lock(m_matchInfoMutex);
  m_matchInfo = *info;
  *(std::end(m_matchInfo.eventName) - 1) = '\0';
  NotifyData(lock, m_matchInfoCallbacks, m_matchInfo);
}

int32_t DriverStationData::RegisterGameDataCallback(
    HAL_GameDataCallback callback, void* param, HAL_Bool initialNotify) {
  std::unique_lock lock(m_gameDataMutex);
  int32_t uid = m_gameDataCallbacks.Register(callback, param);
  if (initialNotify) {
    auto value = m_gameData;
    lock.unlock();
    m_gameDataCallbacks.InvokeOne(uid, &value);
  }
  return uid;
}

void DriverStationData::CancelGameDataCallback(int32_t uid) {
  m_gameDataCallbacks.Cancel(uid);
}

void DriverStationData::GetGameData(HAL_GameData* gameData) {
  std::scoped_lock lock(m_gameDataMutex);
  *gameData = m_gameData;
}

void DriverStationData::SetGameData(std::string_view gameData) {
  std::unique_lock lock(m_gameDataMutex);
  auto copied =
      gameData.copy(m_gameData.gameData, sizeof(m_gameData.gameData) - 1);
  m_gameData.gameData[copied] = '\0';
  NotifyData(lock, m_gameDataCallbacks, m_gameData);
}

int32_t DriverStationData::RegisterNewDataCallback(HAL_NotifyCallback callback,
                                                   void* param,
                                                   HAL_Bool initialNotify) {
  int32_t uid = m_newDataCallbacks.Register(callback, param);
  if (initialNotify) {
    HAL_Value empty;
    empty.type = HAL_UNASSIGNED;
    m_newDataCallbacks.InvokeOne(uid, &empty);
  }
  return uid;
}

void DriverStationData::CancelNewDataCallback(int32_t uid) {
  m_newDataCallbacks.Cancel(uid);
}

void DriverStationData::CallNewDataCallbacks() {
  HAL_Value empty;
  empty.type = HAL_UNASSIGNED;
  m_newDataCallbacks(&empty);
}

namespace wpi::hal {
void NewDriverStationData();
}  // namespace wpi::hal

void DriverStationData::NotifyNewData() {
  wpi::hal::NewDriverStationData();
}

void DriverStationData::SetJoystickButton(int32_t stick, int32_t button,
                                          HAL_Bool state) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  if (state) {
    m_joystickData[stick].buttons.buttons |= 1llu << button;
  } else {
    m_joystickData[stick].buttons.buttons &= ~(1llu << button);
  }
  NotifyData(lock, m_joystickButtonsCallbacks, m_joystickData[stick].buttons,
             stick);
}

void DriverStationData::SetJoystickAxis(int32_t stick, int32_t axis,
                                        double value) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  if (axis < 0 || axis >= HAL_MAX_JOYSTICK_AXES) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].axes.axes[axis] = value;
  NotifyData(lock, m_joystickAxesCallbacks, m_joystickData[stick].axes, stick);
}

void DriverStationData::SetJoystickPOV(int32_t stick, int32_t pov,
                                       HAL_JoystickPOV value) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  if (pov < 0 || pov >= HAL_MAX_JOYSTICK_POVS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].povs.povs[pov] = value;
  NotifyData(lock, m_joystickPOVsCallbacks, m_joystickData[stick].povs, stick);
}

void DriverStationData::SetJoystickButtons(int32_t stick, uint64_t buttons) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].buttons.buttons = buttons;
  NotifyData(lock, m_joystickButtonsCallbacks, m_joystickData[stick].buttons,
             stick);
}

void DriverStationData::SetJoystickAxesAvailable(int32_t stick,
                                                 uint16_t available) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].axes.available = available;
  NotifyData(lock, m_joystickAxesCallbacks, m_joystickData[stick].axes, stick);
}

void DriverStationData::SetJoystickPOVsAvailable(int32_t stick,
                                                 uint8_t available) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].povs.available = available;
  NotifyData(lock, m_joystickPOVsCallbacks, m_joystickData[stick].povs, stick);
}

void DriverStationData::SetJoystickButtonsAvailable(int32_t stick,
                                                    uint64_t available) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].buttons.available = available;
  NotifyData(lock, m_joystickButtonsCallbacks, m_joystickData[stick].buttons,
             stick);
}

void DriverStationData::GetJoystickAvailables(int32_t stick,
                                              uint16_t* axesAvailable,
                                              uint64_t* buttonsAvailable,
                                              uint8_t* povsAvailable) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    *axesAvailable = 0;
    *buttonsAvailable = 0;
    *povsAvailable = 0;
    return;
  }
  std::scoped_lock lock(m_joystickDataMutex);
  *axesAvailable = m_joystickData[stick].axes.available;
  *buttonsAvailable = m_joystickData[stick].buttons.available;
  *povsAvailable = m_joystickData[stick].povs.available;
}

void DriverStationData::SetJoystickTouchpadCounts(int32_t stick,
                                                  uint8_t touchpadCount,
                                                  const uint8_t* fingerCount) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].touchpads.count = touchpadCount;
  for (uint8_t i = 0; i < touchpadCount; i++) {
    m_joystickData[stick].touchpads.touchpads[i].count = fingerCount[i];
  }
  NotifyData(lock, m_joystickTouchpadsCallbacks,
             m_joystickData[stick].touchpads, stick);
}

void DriverStationData::SetJoystickTouchpadFinger(int32_t stick,
                                                  int32_t touchpad,
                                                  int32_t finger, HAL_Bool down,
                                                  double x, double y) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  if (touchpad < 0 || touchpad >= HAL_MAX_JOYSTICK_TOUCHPADS) {
    return;
  }
  if (finger < 0 || finger >= HAL_MAX_JOYSTICK_TOUCHPAD_FINGERS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  HAL_JoystickTouchpad& tp =
      m_joystickData[stick].touchpads.touchpads[touchpad];
  tp.fingers[finger].down = down;
  tp.fingers[finger].x = x;
  tp.fingers[finger].y = y;
  NotifyData(lock, m_joystickTouchpadsCallbacks,
             m_joystickData[stick].touchpads, stick);
}

void DriverStationData::SetJoystickIsGamepad(int32_t stick,
                                             HAL_Bool isGamepad) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].descriptor.isGamepad = isGamepad;
  NotifyData(lock, m_joystickDescriptorCallbacks,
             m_joystickData[stick].descriptor, stick);
}

void DriverStationData::SetJoystickGamepadType(int32_t stick, int32_t type) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].descriptor.gamepadType = type;
  NotifyData(lock, m_joystickDescriptorCallbacks,
             m_joystickData[stick].descriptor, stick);
}

void DriverStationData::SetJoystickSupportedOutputs(int32_t stick,
                                                    int32_t supportedOutputs) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  m_joystickData[stick].descriptor.supportedOutputs = supportedOutputs;
  NotifyData(lock, m_joystickDescriptorCallbacks,
             m_joystickData[stick].descriptor, stick);
}

void DriverStationData::SetJoystickName(int32_t stick, std::string_view name) {
  if (stick < 0 || stick >= NUM_JOYSTICKS) {
    return;
  }
  std::unique_lock lock(m_joystickDataMutex);
  auto copied = name.copy(m_joystickData[stick].descriptor.name,
                          sizeof(m_joystickData[stick].descriptor.name) - 1);
  m_joystickData[stick].descriptor.name[copied] = '\0';
  NotifyData(lock, m_joystickDescriptorCallbacks,
             m_joystickData[stick].descriptor, stick);
}

void DriverStationData::SetEventName(std::string_view name) {
  std::unique_lock lock(m_matchInfoMutex);
  auto copied =
      name.copy(m_matchInfo.eventName, sizeof(m_matchInfo.eventName) - 1);
  m_matchInfo.eventName[copied] = '\0';
  NotifyData(lock, m_matchInfoCallbacks, m_matchInfo);
}

void DriverStationData::SetMatchType(HAL_MatchType type) {
  std::unique_lock lock(m_matchInfoMutex);
  m_matchInfo.matchType = type;
  NotifyData(lock, m_matchInfoCallbacks, m_matchInfo);
}

void DriverStationData::SetMatchNumber(int32_t matchNumber) {
  std::unique_lock lock(m_matchInfoMutex);
  m_matchInfo.matchNumber = matchNumber;
  NotifyData(lock, m_matchInfoCallbacks, m_matchInfo);
}

void DriverStationData::SetReplayNumber(int32_t replayNumber) {
  std::unique_lock lock(m_matchInfoMutex);
  m_matchInfo.replayNumber = replayNumber;
  NotifyData(lock, m_matchInfoCallbacks, m_matchInfo);
}

extern "C" {
void HALSIM_ResetDriverStationData(void) {
  SimDriverStationData->ResetData();
}

#define DEFINE_CAPI(TYPE, CAPINAME, LOWERNAME)                                \
  HAL_SIMDATAVALUE_DEFINE_CAPI_NOINDEX(TYPE, HALSIM, DriverStation##CAPINAME, \
                                       SimDriverStationData, LOWERNAME)

DEFINE_CAPI(HAL_Bool, Enabled, enabled)
DEFINE_CAPI(HAL_RobotMode, RobotMode, robotMode)
DEFINE_CAPI(HAL_Bool, EStop, eStop)
DEFINE_CAPI(HAL_Bool, FmsAttached, fmsAttached)
DEFINE_CAPI(HAL_Bool, DsAttached, dsAttached)
DEFINE_CAPI(HAL_AllianceStationID, AllianceStationId, allianceStationId)
DEFINE_CAPI(double, MatchTime, matchTime)
DEFINE_CAPI(int64_t, OpMode, opMode)

int32_t HALSIM_RegisterOpModeOptionsCallback(HAL_OpModeOptionsCallback callback,
                                             void* param,
                                             HAL_Bool initialNotify) {
  return SimDriverStationData->RegisterOpModeOptionsCallback(callback, param,
                                                             initialNotify);
}

void HALSIM_CancelOpModeOptionsCallback(int32_t uid) {
  return SimDriverStationData->CancelOpModeOptionsCallback(uid);
}

struct HAL_OpModeOption* HALSIM_GetOpModeOptions(int32_t* len) {
  return SimDriverStationData->GetOpModeOptions(len);
}

void HALSIM_FreeOpModeOptionsArray(struct HAL_OpModeOption* arr,
                                   size_t length) {
  for (size_t i = 0; i < length; ++i) {
    WPI_FreeString(&arr[i].name);
    WPI_FreeString(&arr[i].group);
    WPI_FreeString(&arr[i].description);
  }
  std::free(arr);
}

#undef DEFINE_CAPI
#define DEFINE_CAPI(name, data)                                                \
  int32_t HALSIM_RegisterJoystick##name##Callback(                             \
      int32_t joystickNum, HAL_Joystick##name##Callback callback, void* param, \
      HAL_Bool initialNotify) {                                                \
    return SimDriverStationData->RegisterJoystick##name##Callback(             \
        joystickNum, callback, param, initialNotify);                          \
  }                                                                            \
                                                                               \
  void HALSIM_CancelJoystick##name##Callback(int32_t uid) {                    \
    SimDriverStationData->CancelJoystick##name##Callback(uid);                 \
  }                                                                            \
                                                                               \
  void HALSIM_GetJoystick##name(int32_t joystickNum, HAL_Joystick##name* d) {  \
    SimDriverStationData->GetJoystick##name(joystickNum, d);                   \
  }                                                                            \
                                                                               \
  void HALSIM_SetJoystick##name(int32_t joystickNum,                           \
                                const HAL_Joystick##name* d) {                 \
    SimDriverStationData->SetJoystick##name(joystickNum, d);                   \
  }

DEFINE_CAPI(Axes, axes)
DEFINE_CAPI(POVs, povs)
DEFINE_CAPI(Buttons, buttons)
DEFINE_CAPI(Touchpads, touchpads)
DEFINE_CAPI(Descriptor, descriptor)

int32_t HALSIM_RegisterJoystickLedsCallback(int32_t joystickNum,
                                            HAL_JoystickLedsCallback callback,
                                            void* param,
                                            HAL_Bool initialNotify) {
  return SimDriverStationData->RegisterJoystickLedsCallback(
      joystickNum, callback, param, initialNotify);
}

void HALSIM_CancelJoystickLedsCallback(int32_t uid) {
  SimDriverStationData->CancelJoystickLedsCallback(uid);
}

void HALSIM_GetJoystickLeds(int32_t joystickNum, int32_t* leds) {
  SimDriverStationData->GetJoystickLeds(joystickNum, leds);
}

void HALSIM_SetJoystickLeds(int32_t joystickNum, int32_t leds) {
  SimDriverStationData->SetJoystickLeds(joystickNum, leds);
}

int32_t HALSIM_RegisterJoystickRumblesCallback(
    int32_t joystickNum, HAL_JoystickRumblesCallback callback, void* param,
    HAL_Bool initialNotify) {
  return SimDriverStationData->RegisterJoystickRumblesCallback(
      joystickNum, callback, param, initialNotify);
}

void HALSIM_CancelJoystickRumblesCallback(int32_t uid) {
  SimDriverStationData->CancelJoystickRumblesCallback(uid);
}

void HALSIM_GetJoystickRumbles(int32_t joystickNum, int32_t* leftRumble,
                               int32_t* rightRumble, int32_t* leftTriggerRumble,
                               int32_t* rightTriggerRumble) {
  SimDriverStationData->GetJoystickRumbles(joystickNum, leftRumble, rightRumble,
                                           leftTriggerRumble,
                                           rightTriggerRumble);
}

void HALSIM_SetJoystickRumbles(int32_t joystickNum, int32_t leftRumble,
                               int32_t rightRumble, int32_t leftTriggerRumble,
                               int32_t rightTriggerRumble) {
  SimDriverStationData->SetJoystickRumbles(joystickNum, leftRumble, rightRumble,
                                           leftTriggerRumble,
                                           rightTriggerRumble);
}

int32_t HALSIM_RegisterMatchInfoCallback(HAL_MatchInfoCallback callback,
                                         void* param, HAL_Bool initialNotify) {
  return SimDriverStationData->RegisterMatchInfoCallback(callback, param,
                                                         initialNotify);
}

void HALSIM_CancelMatchInfoCallback(int32_t uid) {
  SimDriverStationData->CancelMatchInfoCallback(uid);
}

void HALSIM_GetMatchInfo(HAL_MatchInfo* info) {
  SimDriverStationData->GetMatchInfo(info);
}

void HALSIM_SetMatchInfo(const HAL_MatchInfo* info) {
  SimDriverStationData->SetMatchInfo(info);
}

int32_t HALSIM_RegisterGameDataCallback(HAL_GameDataCallback callback,
                                        void* param, HAL_Bool initialNotify) {
  return SimDriverStationData->RegisterGameDataCallback(callback, param,
                                                        initialNotify);
}

void HALSIM_CancelGameDataCallback(int32_t uid) {
  SimDriverStationData->CancelGameDataCallback(uid);
}

void HALSIM_GetGameData(HAL_GameData* gameData) {
  SimDriverStationData->GetGameData(gameData);
}

void HALSIM_SetGameData(const HAL_GameData* gameData) {
  SimDriverStationData->SetGameData(gameData->gameData);
}

int32_t HALSIM_RegisterDriverStationNewDataCallback(HAL_NotifyCallback callback,
                                                    void* param,
                                                    HAL_Bool initialNotify) {
  return SimDriverStationData->RegisterNewDataCallback(callback, param,
                                                       initialNotify);
}

void HALSIM_CancelDriverStationNewDataCallback(int32_t uid) {
  SimDriverStationData->CancelNewDataCallback(uid);
}

void HALSIM_NotifyDriverStationNewData(void) {
  SimDriverStationData->NotifyNewData();
}

void HALSIM_SetJoystickButton(int32_t stick, int32_t button, HAL_Bool state) {
  SimDriverStationData->SetJoystickButton(stick, button, state);
}

void HALSIM_SetJoystickAxis(int32_t stick, int32_t axis, double value) {
  SimDriverStationData->SetJoystickAxis(stick, axis, value);
}

void HALSIM_SetJoystickPOV(int32_t stick, int32_t pov, HAL_JoystickPOV value) {
  SimDriverStationData->SetJoystickPOV(stick, pov, value);
}

void HALSIM_SetJoystickButtonsValue(int32_t stick, uint64_t buttons) {
  SimDriverStationData->SetJoystickButtons(stick, buttons);
}

void HALSIM_SetJoystickAxesAvailable(int32_t stick, uint16_t available) {
  SimDriverStationData->SetJoystickAxesAvailable(stick, available);
}

void HALSIM_SetJoystickPOVsAvailable(int32_t stick, uint8_t available) {
  SimDriverStationData->SetJoystickPOVsAvailable(stick, available);
}

void HALSIM_SetJoystickButtonsAvailable(int32_t stick, uint64_t available) {
  SimDriverStationData->SetJoystickButtonsAvailable(stick, available);
}

void HALSIM_GetJoystickAvailables(int32_t stick, uint16_t* axesAvailable,
                                  uint64_t* buttonsAvailable,
                                  uint8_t* povsAvailable) {
  SimDriverStationData->GetJoystickAvailables(stick, axesAvailable,
                                              buttonsAvailable, povsAvailable);
}

void HALSIM_SetJoystickTouchpadCounts(int32_t stick, uint8_t touchpadCount,
                                      const uint8_t* fingerCount) {
  SimDriverStationData->SetJoystickTouchpadCounts(stick, touchpadCount,
                                                  fingerCount);
}

void HALSIM_SetJoystickTouchpadFinger(int32_t stick, int32_t touchpad,
                                      int32_t finger, HAL_Bool down, double x,
                                      double y) {
  SimDriverStationData->SetJoystickTouchpadFinger(stick, touchpad, finger, down,
                                                  x, y);
}

void HALSIM_SetJoystickIsGamepad(int32_t stick, HAL_Bool isGamepad) {
  SimDriverStationData->SetJoystickIsGamepad(stick, isGamepad);
}

void HALSIM_SetJoystickGamepadType(int32_t stick, int32_t type) {
  SimDriverStationData->SetJoystickGamepadType(stick, type);
}

void HALSIM_SetJoystickSupportedOutputs(int32_t stick,
                                        int32_t supportedOutputs) {
  SimDriverStationData->SetJoystickSupportedOutputs(stick, supportedOutputs);
}

void HALSIM_SetJoystickName(int32_t stick, const WPI_String* name) {
  SimDriverStationData->SetJoystickName(stick, wpi::util::to_string_view(name));
}

void HALSIM_SetGameDataString(const WPI_String* message) {
  SimDriverStationData->SetGameData(wpi::util::to_string_view(message));
}

void HALSIM_SetEventName(const WPI_String* name) {
  SimDriverStationData->SetEventName(wpi::util::to_string_view(name));
}

void HALSIM_SetMatchType(HAL_MatchType type) {
  SimDriverStationData->SetMatchType(type);
}

void HALSIM_SetMatchNumber(int32_t matchNumber) {
  SimDriverStationData->SetMatchNumber(matchNumber);
}

void HALSIM_SetReplayNumber(int32_t replayNumber) {
  SimDriverStationData->SetReplayNumber(replayNumber);
}

#define REGISTER(NAME) \
  SimDriverStationData->NAME.RegisterCallback(callback, param, initialNotify)

void HALSIM_RegisterDriverStationAllCallbacks(HAL_NotifyCallback callback,
                                              void* param,
                                              HAL_Bool initialNotify) {
  REGISTER(enabled);
  REGISTER(robotMode);
  REGISTER(eStop);
  REGISTER(fmsAttached);
  REGISTER(dsAttached);
  REGISTER(allianceStationId);
  REGISTER(matchTime);
}
}  // extern "C"
