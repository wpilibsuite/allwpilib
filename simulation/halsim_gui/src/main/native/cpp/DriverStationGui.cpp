// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "DriverStationGui.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "wpi/glass/Context.hpp"
#include "wpi/glass/Storage.hpp"
#include "wpi/glass/other/AnsiDisplay.hpp"
#include "wpi/glass/other/DS.hpp"
#include "wpi/glass/support/ExtraGuiWidgets.hpp"
#include "wpi/glass/support/NameSetting.hpp"
#include "wpi/gui/wpigui.hpp"
#include "wpi/hal/DashboardOpMode.hpp"
#include "wpi/hal/DriverStationTypes.hpp"
#include "wpi/hal/simulation/DriverStationData.h"
#include "wpi/hal/simulation/MockHooks.hpp"
#include "wpi/halsim/gui/HALDataSource.hpp"
#include "wpi/halsim/gui/HALSimGui.hpp"
#include "wpi/util/SmallVector.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/scope"
#include "wpi/util/string.hpp"

using namespace halsimgui;

namespace {

constexpr int MAX_SDL_JOYSTICKS = 16;
constexpr int KEYBOARD_JOYSTICK_BASE_INDEX = MAX_SDL_JOYSTICKS;

// The Driver Station reserves the top four gamepad buttons for CapSense.
constexpr int CAPSENSE_BUTTON_OFFSET = 60;
constexpr std::array CAPSENSE_NAMES{"Left Stick", "Right Stick", "Left Grip",
                                    "Right Grip"};
static_assert(SDL_GAMEPAD_BUTTON_COUNT <= CAPSENSE_BUTTON_OFFSET);
static_assert(CAPSENSE_BUTTON_OFFSET + CAPSENSE_NAMES.size() == 64);

struct HALJoystickData {
  HALJoystickData() {
    std::memset(&desc, 0, sizeof(desc));
    desc.gamepadType = 0;
    std::memset(&axes, 0, sizeof(axes));
    std::memset(&buttons, 0, sizeof(buttons));
    std::memset(&povs, 0, sizeof(povs));
  }
  HAL_JoystickDescriptor desc;
  HAL_JoystickAxes axes;
  HAL_JoystickButtons buttons;
  HAL_JoystickPOVs povs;
};

class SystemJoystick {
 public:
  virtual ~SystemJoystick() = default;

  bool IsPresent() const { return m_present; }
  bool IsAnyButtonPressed() const { return m_anyButtonPressed; }
  bool IsGamepad() const { return m_isGamepad; }

  virtual void SettingsDisplay() {}
  virtual void Update() = 0;
  virtual const char* GetName() const = 0;
  virtual void GetData(HALJoystickData* data) const = 0;
  virtual const char* GetGUID() const = 0;
  virtual int GetIndex() const = 0;

 protected:
  bool m_present = false;
  bool m_anyButtonPressed = false;
  bool m_isGamepad = false;
};

class SdlSystemJoystick : public SystemJoystick {
 public:
  explicit SdlSystemJoystick(int i) : m_index{i} {}
  ~SdlSystemJoystick() override;

  void Update() override;
  const char* GetName() const override { return m_name ? m_name : "(null)"; }
  void GetData(HALJoystickData* data) const override;
  const char* GetGUID() const override { return m_guid.c_str(); }
  int GetIndex() const override { return m_index; }

 private:
  void Close(bool clearMappings = true);

  int m_index;
  SDL_JoystickID m_instanceId = 0;
  SDL_Joystick* m_joystick = nullptr;
  SDL_Gamepad* m_gamepad = nullptr;
  int m_axisCount = 0;
  std::vector<float> m_axes;
  std::vector<int16_t> m_rawAxes;
  int m_buttonCount = 0;
  std::vector<unsigned char> m_buttons;
  int m_hatCount = 0;
  std::vector<unsigned char> m_hats;
  const char* m_name = nullptr;
  std::string m_guid;
  std::array<float, SDL_GAMEPAD_AXIS_COUNT> m_gamepadAxes{};
  std::array<int16_t, SDL_GAMEPAD_AXIS_COUNT> m_gamepadRawAxes{};
  HAL_JoystickButtons m_gamepadButtons{};
  uint16_t m_gamepadAxesAvailable = 0;
  SDL_GamepadType m_gamepadType = SDL_GAMEPAD_TYPE_UNKNOWN;
};

class KeyboardJoystick : public SystemJoystick {
 public:
  KeyboardJoystick(wpi::glass::Storage& storage, int index);

  void SettingsDisplay() override;
  void Update() override;
  const char* GetName() const override { return m_name; }
  void GetData(HALJoystickData* data) const override { *data = m_data; }
  const char* GetGUID() const override { return m_guid; }
  int GetIndex() const override {
    return m_index + KEYBOARD_JOYSTICK_BASE_INDEX;
  }

  void ClearKey(int key);
  virtual const char* GetKeyName(int key) const = 0;

 protected:
  void EditKey(const char* label, int* key);

  int m_index;
  char m_name[20];
  char m_guid[20];

  static int* s_keyEdit;

  HALJoystickData m_data;

  int& m_axisCount;
  int& m_buttonCount;
  int& m_povCount;

  struct AxisConfig {
    explicit AxisConfig(wpi::glass::Storage& storage);

    int& incKey;
    int& decKey;
    float& keyRate;
    float& decayRate;
    float& maxAbsValue;
  };

  std::vector<std::unique_ptr<wpi::glass::Storage>>& m_axisStorage;
  std::vector<AxisConfig> m_axisConfig;

  static constexpr int MAX_BUTTON_COUNT = 32;
  std::vector<int>& m_buttonKey;

  struct PovConfig {
    explicit PovConfig(wpi::glass::Storage& storage);

    int& keyUp;
    int& keyUpRight;
    int& keyRight;
    int& keyDownRight;
    int& keyDown;
    int& keyDownLeft;
    int& keyLeft;
    int& keyUpLeft;
  };

  std::vector<std::unique_ptr<wpi::glass::Storage>>& m_povStorage;
  std::vector<PovConfig> m_povConfig;
};

class SdlKeyboardJoystick : public KeyboardJoystick {
 public:
  SdlKeyboardJoystick(wpi::glass::Storage& storage, int index);

  const char* GetKeyName(int key) const override;
};

struct RobotJoystick {
  explicit RobotJoystick(wpi::glass::Storage& storage);

  wpi::glass::NameSetting name;
  std::string& guid;
  const SystemJoystick* sys = nullptr;

  HALJoystickData data;

  void Clear() { data = HALJoystickData{}; }
  void Update();
  void SetHAL(int i);
  void GetHAL(int i);
  bool IsButtonPressed(int i) {
    return (data.buttons.buttons & (1llu << i)) != 0;
  }
};

class JoystickModel {
 public:
  explicit JoystickModel(int index);
  ~JoystickModel() {
    HALSIM_CancelDriverStationNewDataCallback(m_callback);
    for (auto* button : buttons) {
      delete button;
    }
  }
  JoystickModel(const JoystickModel&) = delete;
  JoystickModel& operator=(const JoystickModel&) = delete;

  int axisCount;
  uint64_t buttonsAvailable;
  int povCount;
  std::unique_ptr<wpi::glass::DoubleSource> axes[HAL_MAX_JOYSTICK_AXES];
  // use pointer instead of unique_ptr to allow it to be passed directly
  // to DrawLEDSources()
  wpi::glass::BooleanSource* buttons[64]{};
  std::unique_ptr<wpi::glass::IntegerSource> povs[HAL_MAX_JOYSTICK_POVS];

 private:
  static void CallbackFunc(const char*, void* param, const HAL_Value*);

  int m_index;
  int32_t m_callback;
};

class DSSimModel : public wpi::glass::DSModel {
 public:
  DSSimModel();

  wpi::glass::BooleanSource* GetFmsAttachedData() override {
    return &m_fmsAttached;
  }
  wpi::glass::BooleanSource* GetDsAttachedData() override {
    return &m_dsAttached;
  }
  wpi::glass::IntegerSource* GetAllianceStationIdData() override {
    return &m_allianceStationId;
  }
  wpi::glass::DoubleSource* GetMatchTimeData() override { return &m_matchTime; }
  wpi::glass::BooleanSource* GetEStopData() override { return &m_estop; }
  wpi::glass::BooleanSource* GetEnabledData() override { return &m_enabled; }
  wpi::glass::IntegerSource* GetRobotModeData() override {
    return &m_robotMode;
  }
  wpi::glass::StringSource* GetGameData() override { return &m_gameMessage; }

  void SetFmsAttached(bool val) override { m_fmsAttached.SetValue(val); }
  void SetDsAttached(bool val) override { m_dsAttached.SetValue(val); }
  void SetAllianceStationId(int val) override {
    m_allianceStationId.SetValue(val);
  }
  void SetMatchTime(double val) override { m_matchTime.SetValue(val); }
  void SetEStop(bool val) override { m_estop.SetValue(val); }
  void SetEnabled(bool val) override { m_enabled.SetValue(val); }
  void SetRobotMode(RobotMode val) override { m_robotMode.SetValue(val); }
  void SetGameData(std::string_view val) override {
    m_gameMessage.SetValue(val);
  }

  void UpdateHAL();

  void Update() override;

  bool Exists() override { return true; }

  bool IsReadOnly() override;

 private:
  wpi::glass::BooleanSource m_fmsAttached{"DS:FMSAttached"};
  wpi::glass::BooleanSource m_dsAttached{"DS:DSAttached"};
  wpi::glass::IntegerSource m_allianceStationId{"DS:AllianceStationID"};
  wpi::glass::DoubleSource m_matchTime{"DS:MatchTime"};
  wpi::glass::BooleanSource m_estop{"DS:EStop"};
  wpi::glass::BooleanSource m_enabled{"DS:RobotEnabled"};
  wpi::glass::IntegerSource m_robotMode{"DS:RobotMode"};
  double m_startMatchTime = -1.0;
  wpi::glass::StringSource m_gameMessage{"DS:GameData"};
};

}  // namespace

// system joysticks
static std::array<SDL_JoystickID, MAX_SDL_JOYSTICKS> gSdlJoystickIds{};
static std::vector<std::unique_ptr<SystemJoystick>> gSdlJoysticks;
static int gNumSdlJoysticks = 0;
static std::vector<std::unique_ptr<SdlKeyboardJoystick>> gKeyboardJoysticks;

// robot joysticks
static std::vector<RobotJoystick> gRobotJoysticks;
static std::unique_ptr<JoystickModel> gJoystickSources[HAL_MAX_JOYSTICKS];

static void ClearRobotJoystickSystemMappings(const SystemJoystick* sys) {
  for (auto&& joy : gRobotJoysticks) {
    if (joy.sys == sys) {
      joy.sys = nullptr;
    }
  }
}

static void ShutdownSystemJoysticks() {
  gRobotJoysticks.clear();
  gSdlJoysticks.clear();
  gSdlJoystickIds.fill(0);
  gNumSdlJoysticks = 0;
  gKeyboardJoysticks.clear();
}

// DS
static std::unique_ptr<DSSimModel> gDSModel;
static std::unique_ptr<wpi::glass::AnsiDisplayModel> gDisplayModel;

// Window management
std::unique_ptr<DSManager> DriverStationGui::dsManager;

static bool* gpDisableDS = nullptr;
static bool* gpDashboardOpModes = nullptr;
static bool* gpZeroDisconnectedJoysticks = nullptr;
static bool* gpUseEnableDisableHotkeys = nullptr;
static bool* gpUseEstopHotkey = nullptr;
static std::atomic<bool>* gpDSSocketConnected = nullptr;

// OpMode options
namespace {
struct OpModeOption {
  int64_t id;
  std::string name;
  std::string description;
  int32_t textColor;
  int32_t backgroundColor;
};

struct OpModes {
  std::map<int64_t, std::string> ids;
  wpi::util::StringMap<std::vector<OpModeOption>> groups;
};
}  // namespace
static wpi::util::mutex gOpModeOptionsMutex;
static OpModes gAutoOpModes;
static OpModes gTeleopOpModes;
static OpModes gUtilityOpModes;

static void UpdateOpModes(const char* name, void* param,
                          const HAL_OpModeOption* opmodes, int32_t count) {
  std::scoped_lock lock(gOpModeOptionsMutex);
  gAutoOpModes.ids.clear();
  gAutoOpModes.groups.clear();
  gTeleopOpModes.ids.clear();
  gTeleopOpModes.groups.clear();
  gUtilityOpModes.ids.clear();
  gUtilityOpModes.groups.clear();
  for (auto&& o : std::span{opmodes, opmodes + count}) {
    OpModes* vec;
    switch (HAL_OpMode_GetRobotMode(o.id)) {
      case HAL_ROBOT_MODE_AUTONOMOUS:
        vec = &gAutoOpModes;
        break;
      case HAL_ROBOT_MODE_TELEOPERATED:
        vec = &gTeleopOpModes;
        break;
      case HAL_ROBOT_MODE_UTILITY:
        vec = &gUtilityOpModes;
        break;
      default:
        continue;
    }
    vec->ids[o.id] = wpi::util::to_string_view(&o.name);
    vec->groups[wpi::util::to_string_view(&o.group)].emplace_back(
        OpModeOption{o.id, std::string{wpi::util::to_string_view(&o.name)},
                     std::string{wpi::util::to_string_view(&o.description)},
                     o.textColor, o.backgroundColor});
  }
  for (auto&& vec : {&gAutoOpModes, &gTeleopOpModes, &gUtilityOpModes}) {
    for (auto&& [group, options] : vec->groups) {
      std::sort(options.begin(), options.end(),
                [](const OpModeOption& a, const OpModeOption& b) {
                  return a.name < b.name;
                });
    }
  }
}

static inline bool IsDSDisabled() {
  return (gpDisableDS != nullptr && *gpDisableDS) ||
         (gpDSSocketConnected && *gpDSSocketConnected);
}

JoystickModel::JoystickModel(int index) : m_index{index} {
  HAL_JoystickAxes halAxes;
  HALSIM_GetJoystickAxes(index, &halAxes);
  axisCount = static_cast<uint8_t>(16 - std::countl_zero(halAxes.available));
  for (int i = 0; i < axisCount; ++i) {
    axes[i] = std::make_unique<wpi::glass::DoubleSource>(
        std::format("Joystick[{}] Axis[{}]", index, i));
  }

  HAL_JoystickButtons halButtons;
  HALSIM_GetJoystickButtons(index, &halButtons);
  buttonsAvailable = halButtons.available;
  for (int i = 0; i < 64; ++i) {
    if (buttonsAvailable & (1ull << i)) {
      buttons[i] = new wpi::glass::BooleanSource(
          std::format("Joystick[{}] Button[{}]", index, i));
    }
  }

  HAL_JoystickPOVs halPOVs;
  HALSIM_GetJoystickPOVs(index, &halPOVs);
  povCount = static_cast<uint8_t>(8 - std::countl_zero(halPOVs.available));
  for (int i = 0; i < povCount; ++i) {
    povs[i] = std::make_unique<wpi::glass::IntegerSource>(
        std::format("Joystick[{}] POV [{}]", index, i));
  }

  m_callback =
      HALSIM_RegisterDriverStationNewDataCallback(CallbackFunc, this, true);
}

void JoystickModel::CallbackFunc(const char*, void* param, const HAL_Value*) {
  auto self = static_cast<JoystickModel*>(param);

  HAL_JoystickAxes halAxes;
  HALSIM_GetJoystickAxes(self->m_index, &halAxes);
  int halAxesCount = 16 - std::countl_zero(halAxes.available);
  for (int i = 0; i < halAxesCount; ++i) {
    if (auto axis = self->axes[i].get()) {
      axis->SetValue(halAxes.axes[i]);
    }
  }

  HAL_JoystickButtons halButtons;
  HALSIM_GetJoystickButtons(self->m_index, &halButtons);
  int halButtonCount = 64 - std::countl_zero(halButtons.available);
  for (int i = 0; i < halButtonCount; ++i) {
    if (auto button = self->buttons[i]) {
      button->SetValue((halButtons.buttons & (1llu << i)) != 0 ? 1 : 0);
    }
  }

  HAL_JoystickPOVs halPOVs;
  HALSIM_GetJoystickPOVs(self->m_index, &halPOVs);
  int halPovCount = 8 - std::countl_zero(halPOVs.available);
  for (int i = 0; i < halPovCount; ++i) {
    if (auto pov = self->povs[i].get()) {
      pov->SetValue(halPOVs.povs[i]);
    }
  }
}

static float NormalizeJoystickAxis(Sint16 value) {
  if (value < 0) {
    return static_cast<float>(value) / 32768.0f;
  }
  return static_cast<float>(value) / 32767.0f;
}

static double GetSdlTime() {
  static const double frequency = SDL_GetPerformanceFrequency();
  return static_cast<double>(SDL_GetPerformanceCounter()) / frequency;
}

static void AddDriverStationGamepadMappings() {
  static bool mappingsAdded = false;
  if (mappingsAdded) {
    return;
  }
  mappingsAdded = true;

  static constexpr const char* mappings[] = {
      "03000000120c0000170e000000007200,REV USB PS4 Compatible "
      "Gamepad,a:b0,b:b1,x:b2,y:b3,back:b6,guide:b10,start:b7,"
      "leftstick:b8,rightstick:b9,leftshoulder:b4,rightshoulder:b5,"
      "dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,leftx:a0,"
      "lefty:a1,rightx:a2,righty:a3,lefttrigger:a4,righttrigger:a5,"
      "platform:Windows,",
      "03000000120c0000170e000014407801,REV USB PS4 Compatible "
      "Gamepad,a:b0,b:b1,back:b6,dpdown:h0.4,dpleft:h0.8,"
      "dpright:h0.2,dpup:h0.1,guide:b10,leftshoulder:b4,"
      "leftstick:b8,lefttrigger:a2,leftx:a0,lefty:a1,rightshoulder:b5,"
      "rightstick:b9,righttrigger:a5,rightx:a3,righty:a4,start:b7,"
      "x:b2,y:b3,platform:Windows,",
      "03000000120c0000182e000011010000,REV USB PS4 Compatible "
      "Gamepad,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,"
      "dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
      "leftstick:b10,lefttrigger:+a3,leftx:a0,lefty:a1,"
      "rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
      "righty:a5,start:b9,touchpad:b13,x:b0,y:b3,platform:Linux,",
  };

  for (auto mapping : mappings) {
    SDL_AddGamepadMapping(mapping);
  }
}

SdlSystemJoystick::~SdlSystemJoystick() {
  Close(false);
}

void SdlSystemJoystick::Close(bool clearMappings) {
  if (clearMappings) {
    ClearRobotJoystickSystemMappings(this);
  }
  if (m_gamepad) {
    SDL_CloseGamepad(m_gamepad);
    m_gamepad = nullptr;
    m_joystick = nullptr;
  } else if (m_joystick) {
    SDL_CloseJoystick(m_joystick);
    m_joystick = nullptr;
  }
  m_instanceId = 0;
  m_present = false;
  m_isGamepad = false;
  m_axisCount = 0;
  m_buttonCount = 0;
  m_hatCount = 0;
  m_axes.clear();
  m_rawAxes.clear();
  m_buttons.clear();
  m_hats.clear();
  m_name = nullptr;
  m_guid.clear();
  m_gamepadAxes.fill(0);
  m_gamepadRawAxes.fill(0);
  m_gamepadButtons = {};
  m_gamepadAxesAvailable = 0;
  m_gamepadType = SDL_GAMEPAD_TYPE_UNKNOWN;
}

void SdlSystemJoystick::Update() {
  SDL_JoystickID instanceId = gSdlJoystickIds[m_index];
  bool wasPresent = m_present && instanceId == m_instanceId;

  if (instanceId == 0) {
    if (m_instanceId != 0 || m_present || m_joystick || m_gamepad) {
      Close();
    }
    return;
  }

  if (instanceId != m_instanceId) {
    Close();
    m_instanceId = instanceId;
    if (SDL_IsGamepad(instanceId)) {
      m_gamepad = SDL_OpenGamepad(instanceId);
      m_joystick = m_gamepad ? SDL_GetGamepadJoystick(m_gamepad) : nullptr;
    }
    if (m_gamepad && !m_joystick) {
      SDL_CloseGamepad(m_gamepad);
      m_gamepad = nullptr;
    }
    if (!m_joystick) {
      m_joystick = SDL_OpenJoystick(instanceId);
    }
    if (!m_joystick) {
      Close();
      return;
    }
  }

  // Keep this device's axes, buttons and contacts in the same SDL update.
  SDL_LockJoysticks();
  wpi::util::scope_exit unlock{[] { SDL_UnlockJoysticks(); }};
  m_present = SDL_JoystickConnected(m_joystick);
  if (!m_present) {
    Close();
    return;
  }

  m_axisCount = (std::max)(0, SDL_GetNumJoystickAxes(m_joystick));
  m_buttonCount = (std::max)(0, SDL_GetNumJoystickButtons(m_joystick));
  m_hatCount = (std::max)(0, SDL_GetNumJoystickHats(m_joystick));
  m_axes.resize(m_axisCount);
  m_rawAxes.resize(m_axisCount);
  m_buttons.resize(m_buttonCount);
  m_hats.resize(m_hatCount);
  for (int i = 0; i < m_axisCount; ++i) {
    auto rawAxis = SDL_GetJoystickAxis(m_joystick, i);
    m_rawAxes[i] = rawAxis;
    m_axes[i] = NormalizeJoystickAxis(rawAxis);
  }
  for (int i = 0; i < m_buttonCount; ++i) {
    m_buttons[i] = SDL_GetJoystickButton(m_joystick, i) ? 1 : 0;
  }
  for (int i = 0; i < m_hatCount; ++i) {
    m_hats[i] = SDL_GetJoystickHat(m_joystick, i);
  }

  m_isGamepad = m_gamepad != nullptr;
  m_gamepadAxesAvailable = 0;
  m_gamepadButtons = {};
  if (m_isGamepad) {
    m_gamepadType = SDL_GetGamepadType(m_gamepad);
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
      auto axis = static_cast<SDL_GamepadAxis>(i);
      if (SDL_GamepadHasAxis(m_gamepad, axis)) {
        m_gamepadAxesAvailable |= 1 << i;
      }
      auto rawAxis = SDL_GetGamepadAxis(m_gamepad, axis);
      m_gamepadRawAxes[i] = rawAxis;
      m_gamepadAxes[i] = NormalizeJoystickAxis(rawAxis);
    }
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
      auto button = static_cast<SDL_GamepadButton>(i);
      if (SDL_GamepadHasButton(m_gamepad, button)) {
        m_gamepadButtons.available |= 1ull << i;
        if (SDL_GetGamepadButton(m_gamepad, button)) {
          m_gamepadButtons.buttons |= 1ull << i;
        }
      }
    }

    // CMake builds may use an older system SDL.
#if SDL_VERSION_ATLEAST(3, 5, 2)
    static_assert(SDL_GAMEPAD_CAPSENSE_COUNT == CAPSENSE_NAMES.size());
    for (int i = 0; i < SDL_GAMEPAD_CAPSENSE_COUNT; ++i) {
      auto sensor = static_cast<SDL_GamepadCapSenseType>(i);
      if (SDL_GamepadHasCapSense(m_gamepad, sensor)) {
        auto bit = 1ull << (CAPSENSE_BUTTON_OFFSET + i);
        m_gamepadButtons.available |= bit;
        if (SDL_GetGamepadCapSense(m_gamepad, sensor)) {
          m_gamepadButtons.buttons |= bit;
        }
      }
    }
#endif
  }

  m_anyButtonPressed = false;
  for (int j = 0; j < m_buttonCount; ++j) {
    if (m_buttons[j]) {
      m_anyButtonPressed = true;
      break;
    }
  }
  for (int j = 0; j < m_hatCount; ++j) {
    if (m_hats[j] != SDL_HAT_CENTERED) {
      m_anyButtonPressed = true;
      break;
    }
  }

  if (!m_present || wasPresent) {
    return;
  }
  m_name = SDL_GetJoystickName(m_joystick);

  // try to find matching GUID
  char guid[33];
  SDL_GUIDToString(SDL_GetJoystickGUID(m_joystick), guid, sizeof(guid));
  m_guid = guid;
  for (auto&& joy : gRobotJoysticks) {
    if (m_guid == joy.guid) {
      joy.sys = this;
      break;
    }
  }
}

void SdlSystemJoystick::GetData(HALJoystickData* data) const {
  if (!m_present) {
    return;
  }

  // Use SDL's standardized gamepad mapping when this is a gamepad.
  const float* sysAxes = m_axes.data();
  const int16_t* sysRawAxes = m_rawAxes.data();
  int axesCount = m_axisCount;
  int povsCount = m_hatCount;
  uint16_t axesAvailable = 0;
  if (m_isGamepad) {
    sysAxes = m_gamepadAxes.data();
    sysRawAxes = m_gamepadRawAxes.data();
    data->buttons = m_gamepadButtons;
    axesCount = SDL_GAMEPAD_AXIS_COUNT;
    povsCount = 0;
    axesAvailable = m_gamepadAxesAvailable;
  }

  // copy into HAL structures
  data->desc.isGamepad = m_isGamepad ? 1 : 0;
  data->desc.gamepadType =
      m_isGamepad ? static_cast<uint8_t>(m_gamepadType) : 0;
  std::strncpy(data->desc.name, m_name, sizeof(data->desc.name) - 1);
  data->desc.name[sizeof(data->desc.name) - 1] = '\0';
  axesCount = (std::min)(axesCount, HAL_MAX_JOYSTICK_AXES);
  povsCount = (std::min)(povsCount, HAL_MAX_JOYSTICK_POVS);

  if (!m_isGamepad) {
    axesAvailable = (1 << axesCount) - 1;
    int buttonCount = (std::min)(m_buttonCount, 64);
    if (buttonCount < 64) {
      data->buttons.available = (1ULL << buttonCount) - 1;
    } else {
      data->buttons.available = (std::numeric_limits<uint64_t>::max)();
    }
    for (int j = 0; j < buttonCount; ++j) {
      data->buttons.buttons |= (m_buttons[j] ? 1ull : 0ull) << j;
    }
  }
  data->axes.available = axesAvailable;
  data->povs.available = (1 << povsCount) - 1;

  for (int j = 0; j < axesCount; ++j) {
    data->axes.axes[j] = sysAxes[j];
    data->axes.raw[j] = sysRawAxes[j];
  }

  for (int j = 0; j < povsCount; ++j) {
#if __GNUC__ >= 12
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstringop-overflow="
#endif  // __GNUC__ >= 12
    // SDL hat states use the same bit layout as HAL joystick POVs.
    data->povs.povs[j] = static_cast<HAL_JoystickPOV>(m_hats[j]);
#if __GNUC__ >= 12
#pragma GCC diagnostic pop
#endif  // __GNUC__ >= 12
  }
}

KeyboardJoystick::AxisConfig::AxisConfig(wpi::glass::Storage& storage)
    : incKey{storage.GetInt("incKey", -1)},
      decKey{storage.GetInt("decKey", -1)},
      keyRate{storage.GetFloat("keyRate", 0.05f)},
      decayRate{storage.GetFloat("decayRate", 0.05f)},
      maxAbsValue{storage.GetFloat("maxAbsValue", 1.0f)} {
  // sanity check the key ranges
  if (incKey < ImGuiKey_NamedKey_BEGIN || incKey >= ImGuiKey_NamedKey_END) {
    incKey = -1;
  }
  if (decKey < ImGuiKey_NamedKey_BEGIN || decKey >= ImGuiKey_NamedKey_END) {
    decKey = -1;
  }
}

KeyboardJoystick::PovConfig::PovConfig(wpi::glass::Storage& storage)
    : keyUp{storage.GetInt("keyUp", -1)},
      keyUpRight{storage.GetInt("keyUpRight", -1)},
      keyRight{storage.GetInt("keyRight", -1)},
      keyDownRight{storage.GetInt("keyDownRight", -1)},
      keyDown{storage.GetInt("keyDown", -1)},
      keyDownLeft{storage.GetInt("keyDownLeft", -1)},
      keyLeft{storage.GetInt("keyLeft", -1)},
      keyUpLeft{storage.GetInt("keyUpLeft", -1)} {
  // sanity check the key ranges
  if (keyUp < ImGuiKey_NamedKey_BEGIN || keyUp >= ImGuiKey_NamedKey_END) {
    keyUp = -1;
  }
  if (keyUpRight < ImGuiKey_NamedKey_BEGIN ||
      keyUpRight >= ImGuiKey_NamedKey_END) {
    keyUpRight = -1;
  }
  if (keyRight < ImGuiKey_NamedKey_BEGIN || keyRight >= ImGuiKey_NamedKey_END) {
    keyRight = -1;
  }
  if (keyDownRight < ImGuiKey_NamedKey_BEGIN ||
      keyDownRight >= ImGuiKey_NamedKey_END) {
    keyDownRight = -1;
  }
  if (keyDown < ImGuiKey_NamedKey_BEGIN || keyDown >= ImGuiKey_NamedKey_END) {
    keyDown = -1;
  }
  if (keyDownLeft < ImGuiKey_NamedKey_BEGIN ||
      keyDownLeft >= ImGuiKey_NamedKey_END) {
    keyDownLeft = -1;
  }
  if (keyLeft < ImGuiKey_NamedKey_BEGIN || keyLeft >= ImGuiKey_NamedKey_END) {
    keyLeft = -1;
  }
  if (keyUpLeft < ImGuiKey_NamedKey_BEGIN ||
      keyUpLeft >= ImGuiKey_NamedKey_END) {
    keyUpLeft = -1;
  }
}

KeyboardJoystick::KeyboardJoystick(wpi::glass::Storage& storage, int index)
    : m_index{index},
      m_axisCount{storage.GetInt("axisCount", -1)},
      m_buttonCount{storage.GetInt("buttonCount", -1)},
      m_povCount{storage.GetInt("povCount", -1)},
      m_axisStorage{storage.GetChildArray("axisConfig")},
      m_buttonKey{storage.GetIntArray("buttonKeys")},
      m_povStorage{storage.GetChildArray("povConfig")} {
  wpi::util::format_to_n_c_str(m_name, sizeof(m_name), "Keyboard {}", index);
  wpi::util::format_to_n_c_str(m_guid, sizeof(m_guid), "Keyboard{}", index);

  // init axes
  for (auto&& axisConfig : m_axisStorage) {
    m_axisConfig.emplace_back(*axisConfig);
  }

  // sanity check the button key ranges
  for (auto&& key : m_buttonKey) {
    if (key < ImGuiKey_NamedKey_BEGIN || key >= ImGuiKey_NamedKey_END) {
      key = -1;
    }
  }

  // init POVs
  for (auto&& povConfig : m_povStorage) {
    m_povConfig.emplace_back(*povConfig);
  }

  // init desc structure
  m_data.desc.isGamepad = 0;
  m_data.desc.gamepadType = 1;  // Standard
  std::strncpy(m_data.desc.name, m_name, 256);
}

int* KeyboardJoystick::s_keyEdit = nullptr;

void KeyboardJoystick::EditKey(const char* label, int* key) {
  ImGui::PushID(label);
  ImGui::Text("%s", label);
  ImGui::SameLine();

  char editLabel[32];
  if (s_keyEdit == key) {
    wpi::util::format_to_n_c_str(editLabel, sizeof(editLabel),
                                 "(press key)###edit");
  } else {
    wpi::util::format_to_n_c_str(editLabel, sizeof(editLabel), "{}###edit",
                                 GetKeyName(*key));
  }

  if (ImGui::SmallButton(editLabel)) {
    s_keyEdit = key;
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Clear")) {
    *key = -1;
  }
  ImGui::PopID();
}

void KeyboardJoystick::SettingsDisplay() {
  if (s_keyEdit) {
    ImGuiIO& io = ImGui::GetIO();
    // NOLINTNEXTLINE(bugprone-sizeof-expression)
    for (int i = ImGuiKey_NamedKey_BEGIN; i < ImGuiKey_NamedKey_END; ++i) {
      if (io.KeysData[i - ImGuiKey_NamedKey_BEGIN].Down) {
        // remove all other uses
        for (auto&& joy : gKeyboardJoysticks) {
          joy->ClearKey(i);
        }
        *s_keyEdit = i;
        s_keyEdit = nullptr;
        break;
      }
    }
  }

  char label[64];
  ImGui::PushItemWidth(ImGui::GetFontSize() * 6);
  // axes
  if (ImGui::CollapsingHeader("Axes", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::PushID("Axes");
    if (ImGui::InputInt("Count", &m_axisCount)) {
      if (m_axisCount < 0) {
        m_axisCount = 0;
      } else if (m_axisCount > HAL_MAX_JOYSTICK_AXES) {
        m_axisCount = HAL_MAX_JOYSTICK_AXES;
      }
    }
    while (m_axisCount > static_cast<int>(m_axisConfig.size())) {
      m_axisStorage.emplace_back(std::make_unique<wpi::glass::Storage>());
      m_axisConfig.emplace_back(*m_axisStorage.back());
    }
    for (int i = 0; i < m_axisCount; ++i) {
      wpi::util::format_to_n_c_str(label, sizeof(label), "Axis {}", i);

      if (ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen)) {
        EditKey("Increase", &m_axisConfig[i].incKey);
        EditKey("Decrease", &m_axisConfig[i].decKey);
        ImGui::InputFloat("Key Rate", &m_axisConfig[i].keyRate);
        ImGui::InputFloat("Decay Rate", &m_axisConfig[i].decayRate);

        float maxAbsValue = m_axisConfig[i].maxAbsValue;
        if (ImGui::InputFloat("Max Absolute Value", &maxAbsValue)) {
          m_axisConfig[i].maxAbsValue = std::clamp(maxAbsValue, -1.0f, 1.0f);
        }

        ImGui::TreePop();
      }
    }
    ImGui::PopID();
  }

  // buttons
  if (ImGui::CollapsingHeader("Buttons", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::PushID("Buttons");
    if (ImGui::InputInt("Count", &m_buttonCount)) {
      if (m_buttonCount < 0) {
        m_buttonCount = 0;
      }
      if (m_buttonCount > MAX_BUTTON_COUNT) {
        m_buttonCount = MAX_BUTTON_COUNT;
      }
    }
    while (m_buttonCount > static_cast<int>(m_buttonKey.size())) {
      m_buttonKey.emplace_back(-1);
    }
    for (int i = 0; i < m_buttonCount; ++i) {
      wpi::util::format_to_n_c_str(label, sizeof(label), "Button {}", i);

      EditKey(label, &m_buttonKey[i]);
    }
    ImGui::PopID();
  }

  // povs
  if (ImGui::CollapsingHeader("POVs", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::PushID("POVs");
    if (ImGui::InputInt("Count", &m_povCount)) {
      if (m_povCount < 0) {
        m_povCount = 0;
      }
      if (m_povCount > HAL_MAX_JOYSTICK_POVS) {
        m_povCount = HAL_MAX_JOYSTICK_POVS;
      }
    }
    while (m_povCount > static_cast<int>(m_povConfig.size())) {
      m_povStorage.emplace_back(std::make_unique<wpi::glass::Storage>());
      m_povConfig.emplace_back(*m_povStorage.back());
    }
    for (int i = 0; i < m_povCount; ++i) {
      wpi::util::format_to_n_c_str(label, sizeof(label), "POV {}", i);

      if (ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen)) {
        EditKey("        Up", &m_povConfig[i].keyUp);
        EditKey("  Up Right", &m_povConfig[i].keyUpRight);
        EditKey("     Right", &m_povConfig[i].keyRight);
        EditKey("Down Right", &m_povConfig[i].keyDownRight);
        EditKey("      Down", &m_povConfig[i].keyDown);
        EditKey(" Down Left", &m_povConfig[i].keyDownLeft);
        EditKey("      Left", &m_povConfig[i].keyLeft);
        EditKey("   Up Left", &m_povConfig[i].keyUpLeft);
        ImGui::TreePop();
      }
    }
    ImGui::PopID();
  }

  ImGui::PopItemWidth();
}

static inline bool IsKeyDown(ImGuiIO& io, int key) {
  return key >= ImGuiKey_NamedKey_BEGIN && key < ImGuiKey_NamedKey_END &&
         io.KeysData[key - ImGuiKey_NamedKey_BEGIN].Down;
}

void KeyboardJoystick::Update() {
  ImGuiIO& io = ImGui::GetIO();

  if (m_axisCount < 0) {
    m_axisCount = 0;
  }
  if (m_buttonCount < 0) {
    m_buttonCount = 0;
  }
  if (m_povCount < 0) {
    m_povCount = 0;
  }

  int axesCount =
      (std::min)(m_axisCount, static_cast<int>(m_axisConfig.size()));
  int buttonsCount =
      (std::min)(m_buttonCount, static_cast<int>(m_buttonKey.size()));
  int povsCount = (std::min)(m_povCount, static_cast<int>(m_povConfig.size()));

  m_data.axes.available = (1 << axesCount) - 1;
  m_data.povs.available = (1 << povsCount) - 1;
  if (buttonsCount >= 64) {
    m_data.buttons.available = (std::numeric_limits<uint64_t>::max)();
  } else {
    m_data.buttons.available = (1u << buttonsCount) - 1;
  }

  if (m_data.axes.available > 0 || m_data.buttons.available > 0 ||
      m_data.povs.available > 0) {
    m_present = true;
  }

  // axes
  for (int i = 0; i < axesCount; ++i) {
    auto& config = m_axisConfig[i];
    float& axisValue = m_data.axes.axes[i];
    // increase/decrease while key held down (to saturation); decay back to 0
    if (IsKeyDown(io, config.incKey)) {
      axisValue += config.keyRate;
      if (axisValue > config.maxAbsValue) {
        axisValue = config.maxAbsValue;
      }
    } else if (axisValue > 0) {
      if (axisValue < config.decayRate) {
        axisValue = 0;
      } else {
        axisValue -= config.decayRate;
      }
    }

    if (IsKeyDown(io, config.decKey)) {
      axisValue -= config.keyRate;
      if (axisValue < -config.maxAbsValue) {
        axisValue = -config.maxAbsValue;
      }
    } else if (axisValue < 0) {
      if (axisValue > -config.decayRate) {
        axisValue = 0;
      } else {
        axisValue += config.decayRate;
      }
    }
  }

  // buttons
  m_data.buttons.buttons = 0;
  m_anyButtonPressed = false;
  for (int i = 0; i < buttonsCount; ++i) {
    if (IsKeyDown(io, m_buttonKey[i])) {
      m_data.buttons.buttons |= 1llu << i;
      m_anyButtonPressed = true;
    }
  }

  // povs
  for (int i = 0; i < povsCount; ++i) {
    auto& config = m_povConfig[i];
    auto& povValue = m_data.povs.povs[i];
    povValue = HAL_JOYSTICK_POV_CENTERED;
    if (IsKeyDown(io, config.keyUp)) {
      povValue = HAL_JOYSTICK_POV_UP;
    } else if (IsKeyDown(io, config.keyUpRight)) {
      povValue = HAL_JOYSTICK_POV_RIGHT_UP;
    } else if (IsKeyDown(io, config.keyRight)) {
      povValue = HAL_JOYSTICK_POV_RIGHT;
    } else if (IsKeyDown(io, config.keyDownRight)) {
      povValue = HAL_JOYSTICK_POV_RIGHT_DOWN;
    } else if (IsKeyDown(io, config.keyDown)) {
      povValue = HAL_JOYSTICK_POV_DOWN;
    } else if (IsKeyDown(io, config.keyDownLeft)) {
      povValue = HAL_JOYSTICK_POV_LEFT_DOWN;
    } else if (IsKeyDown(io, config.keyLeft)) {
      povValue = HAL_JOYSTICK_POV_LEFT;
    } else if (IsKeyDown(io, config.keyUpLeft)) {
      povValue = HAL_JOYSTICK_POV_LEFT_UP;
    }
  }

  // try to find matching GUID
  for (auto&& joy : gRobotJoysticks) {
    if (m_guid == joy.guid) {
      joy.sys = this;
      break;
    }
  }
}

void KeyboardJoystick::ClearKey(int key) {
  for (auto&& config : m_axisConfig) {
    if (config.incKey == key) {
      config.incKey = -1;
    }
    if (config.decKey == key) {
      config.decKey = -1;
    }
  }
  for (auto&& buttonKey : m_buttonKey) {
    if (buttonKey == key) {
      buttonKey = -1;
    }
  }
  for (auto&& config : m_povConfig) {
    if (config.keyUp == key) {
      config.keyUp = -1;
    }
    if (config.keyUpRight == key) {
      config.keyUpRight = -1;
    }
    if (config.keyRight == key) {
      config.keyRight = -1;
    }
    if (config.keyDownRight == key) {
      config.keyDownRight = -1;
    }
    if (config.keyDown == key) {
      config.keyDown = -1;
    }
    if (config.keyDownLeft == key) {
      config.keyDownLeft = -1;
    }
    if (config.keyLeft == key) {
      config.keyLeft = -1;
    }
    if (config.keyUpLeft == key) {
      config.keyUpLeft = -1;
    }
  }
}

SdlKeyboardJoystick::SdlKeyboardJoystick(wpi::glass::Storage& storage,
                                         int index)
    : KeyboardJoystick{storage, index} {
  // set up a default keyboard config for 0, 1, and 2
  if (index == 0) {
    if (m_axisCount == -1 && m_axisStorage.empty()) {
      m_axisCount = 3;
      for (int i = 0; i < 3; ++i) {
        m_axisStorage.emplace_back(std::make_unique<wpi::glass::Storage>());
        m_axisConfig.emplace_back(*m_axisStorage.back());
      }
      m_axisConfig[0].incKey = ImGuiKey_D;
      m_axisConfig[0].decKey = ImGuiKey_A;
      m_axisConfig[1].incKey = ImGuiKey_S;
      m_axisConfig[1].decKey = ImGuiKey_W;
      m_axisConfig[2].incKey = ImGuiKey_R;
      m_axisConfig[2].decKey = ImGuiKey_E;
      m_axisConfig[2].keyRate = 0.01f;
      m_axisConfig[2].decayRate = 0;  // works like a throttle
    }
    if (m_buttonCount == -1 && m_buttonKey.empty()) {
      m_buttonCount = 4;
      m_buttonKey.resize(4);
      m_buttonKey[0] = ImGuiKey_Z;
      m_buttonKey[1] = ImGuiKey_X;
      m_buttonKey[2] = ImGuiKey_C;
      m_buttonKey[3] = ImGuiKey_V;
    }
    if (m_povCount == -1 && m_povStorage.empty()) {
      m_povCount = 1;
      m_povStorage.emplace_back(std::make_unique<wpi::glass::Storage>());
      m_povConfig.emplace_back(*m_povStorage.back());
      m_povConfig[0].keyUp = ImGuiKey_Keypad8;
      m_povConfig[0].keyUpRight = ImGuiKey_Keypad9;
      m_povConfig[0].keyRight = ImGuiKey_Keypad6;
      m_povConfig[0].keyDownRight = ImGuiKey_Keypad3;
      m_povConfig[0].keyDown = ImGuiKey_Keypad2;
      m_povConfig[0].keyDownLeft = ImGuiKey_Keypad1;
      m_povConfig[0].keyLeft = ImGuiKey_Keypad4;
      m_povConfig[0].keyUpLeft = ImGuiKey_Keypad7;
    }
  } else if (index == 1) {
    if (m_axisCount == -1 && m_axisStorage.empty()) {
      m_axisCount = 2;
      for (int i = 0; i < 2; ++i) {
        m_axisStorage.emplace_back(std::make_unique<wpi::glass::Storage>());
        m_axisConfig.emplace_back(*m_axisStorage.back());
      }
      m_axisConfig[0].incKey = ImGuiKey_L;
      m_axisConfig[0].decKey = ImGuiKey_J;
      m_axisConfig[1].incKey = ImGuiKey_K;
      m_axisConfig[1].decKey = ImGuiKey_I;
    }
    if (m_buttonCount == -1 && m_buttonKey.empty()) {
      m_buttonCount = 4;
      m_buttonKey.resize(4);
      m_buttonKey[0] = ImGuiKey_M;
      m_buttonKey[1] = ImGuiKey_Comma;
      m_buttonKey[2] = ImGuiKey_Period;
      m_buttonKey[3] = ImGuiKey_Slash;
    }
  } else if (index == 2) {
    if (m_axisCount == -1 && m_axisStorage.empty()) {
      m_axisCount = 2;
      for (int i = 0; i < 2; ++i) {
        m_axisStorage.emplace_back(std::make_unique<wpi::glass::Storage>());
        m_axisConfig.emplace_back(*m_axisStorage.back());
      }
      m_axisConfig[0].incKey = ImGuiKey_RightArrow;
      m_axisConfig[0].decKey = ImGuiKey_LeftArrow;
      m_axisConfig[1].incKey = ImGuiKey_DownArrow;
      m_axisConfig[1].decKey = ImGuiKey_UpArrow;
    }
    if (m_buttonCount == -1 && m_buttonKey.empty()) {
      m_buttonCount = 6;
      m_buttonKey.resize(6);
      m_buttonKey[0] = ImGuiKey_Insert;
      m_buttonKey[1] = ImGuiKey_Home;
      m_buttonKey[2] = ImGuiKey_PageUp;
      m_buttonKey[3] = ImGuiKey_Delete;
      m_buttonKey[4] = ImGuiKey_End;
      m_buttonKey[5] = ImGuiKey_PageDown;
    }
  }
}

const char* SdlKeyboardJoystick::GetKeyName(int key) const {
  if (key < 0) {
    return "(None)";
  }
  return ImGui::GetKeyName(static_cast<ImGuiKey>(key));
}

RobotJoystick::RobotJoystick(wpi::glass::Storage& storage)
    : name{storage.GetString("name")}, guid{storage.GetString("guid")} {}

void RobotJoystick::Update() {
  Clear();
  if (sys) {
    sys->GetData(&data);
  }
}

void RobotJoystick::SetHAL(int i) {
  if ((gpZeroDisconnectedJoysticks != nullptr &&
       !gpZeroDisconnectedJoysticks) &&
      (!sys || !sys->IsPresent())) {
    return;
  }
  // set at HAL level
  HALSIM_SetJoystickDescriptor(i, &data.desc);
  HALSIM_SetJoystickAxes(i, &data.axes);
  HALSIM_SetJoystickButtons(i, &data.buttons);
  HALSIM_SetJoystickPOVs(i, &data.povs);
}

void RobotJoystick::GetHAL(int i) {
  HALSIM_GetJoystickDescriptor(i, &data.desc);
  HALSIM_GetJoystickAxes(i, &data.axes);
  HALSIM_GetJoystickButtons(i, &data.buttons);
  HALSIM_GetJoystickPOVs(i, &data.povs);
}

static void DriverStationSetRobotMode(HAL_RobotMode mode) {
  if (!HALSIM_GetDriverStationDsAttached()) {
    // initialize DS bits too
    gDSModel->SetDsAttached(true);
    gDSModel->SetEnabled(false);
    gDSModel->SetRobotMode(static_cast<DSSimModel::RobotMode>(mode));
    gDSModel->UpdateHAL();
  }
  HALSIM_SetDriverStationDsAttached(true);
  HALSIM_SetDriverStationEnabled(false);
  HALSIM_SetDriverStationOpMode(0);
  HALSIM_SetDriverStationRobotMode(mode);
}

static void DriverStationSetEnabled(bool enabled) {
  gDSModel->SetEnabled(enabled);
  gDSModel->UpdateHAL();
  HALSIM_SetDriverStationEnabled(enabled);
}

static void DriverStationExecute() {
  // update sources
  for (int i = 0; i < HAL_MAX_JOYSTICKS; ++i) {
    auto& source = gJoystickSources[i];
    uint16_t axesAvailable;
    uint8_t povsAvailable;
    uint64_t buttonsAvailable;
    HALSIM_GetJoystickAvailables(i, &axesAvailable, &buttonsAvailable,
                                 &povsAvailable);
    if (axesAvailable != 0 || buttonsAvailable != 0 || povsAvailable != 0) {
      uint8_t axesCount =
          static_cast<uint8_t>(16 - std::countl_zero(axesAvailable));
      uint8_t povCount =
          static_cast<uint8_t>(8 - std::countl_zero(povsAvailable));

      if (!source || source->axisCount != axesCount ||
          source->buttonsAvailable != buttonsAvailable ||
          source->povCount != povCount) {
        source.reset();
        source = std::make_unique<JoystickModel>(i);
      }
    } else {
      source.reset();
    }
  }

  static bool prevDisableDS = false;

  bool disableDS = IsDSDisabled();
  if (auto win = DriverStationGui::dsManager->GetWindow("System Joysticks")) {
    if (disableDS && !prevDisableDS) {
      win->SetVisibility(wpi::glass::Window::DISABLED);
    } else if (!disableDS && (prevDisableDS || !win->IsEnabled())) {
      win->SetVisibility(wpi::glass::Window::SHOW);
    }
  }
  prevDisableDS = disableDS;

  if (disableDS) {
    gDSModel->Update();
    return;
  }

  if (*gpDashboardOpModes) {
    wpi::hal::EnableDashboardOpMode();
  }

  double curTime = GetSdlTime();

  // update system joysticks
  AddDriverStationGamepadMappings();
  SDL_UpdateJoysticks();
  SDL_UpdateGamepads();
  int joystickCount = 0;
  SDL_JoystickID* joystickIds = SDL_GetJoysticks(&joystickCount);

  // Keep connected instance IDs in their existing slots so SDL ordering changes
  // do not silently remap robot joystick ports.
  for (auto&& slotId : gSdlJoystickIds) {
    if (slotId != 0 &&
        (!joystickIds || std::find(joystickIds, joystickIds + joystickCount,
                                   slotId) == joystickIds + joystickCount)) {
      slotId = 0;
    }
  }

  if (joystickIds) {
    for (int i = 0; i < joystickCount; ++i) {
      if (std::find(gSdlJoystickIds.begin(), gSdlJoystickIds.end(),
                    joystickIds[i]) != gSdlJoystickIds.end()) {
        continue;
      }

      auto emptySlot =
          std::find(gSdlJoystickIds.begin(), gSdlJoystickIds.end(), 0);
      if (emptySlot == gSdlJoystickIds.end()) {
        break;
      }
      *emptySlot = joystickIds[i];
    }
    SDL_free(joystickIds);
  }

  gNumSdlJoysticks = 0;
  for (int i = 0; i < MAX_SDL_JOYSTICKS; ++i) {
    gSdlJoysticks[i]->Update();
    if (gSdlJoysticks[i]->IsPresent()) {
      gNumSdlJoysticks = i + 1;
    }
  }
  for (auto&& joy : gKeyboardJoysticks) {
    joy->Update();
  }

  // update robot joysticks
  for (auto&& joy : gRobotJoysticks) {
    joy.Update();
  }

  bool isAttached = HALSIM_GetDriverStationDsAttached();
  bool isEnabled = HALSIM_GetDriverStationEnabled();
  HAL_RobotMode robotMode = HALSIM_GetDriverStationRobotMode();
  int64_t opMode = HALSIM_GetDriverStationOpMode();
  bool started = HALSIM_GetProgramStarted();
  int64_t programOpMode = wpi::hal::sim::GetProgramState().GetOpModeId();

  // Robot state
  {
    // DS hotkeys
    bool enableHotkey = false;
    bool disableHotkey = false;
    if (gpUseEnableDisableHotkeys != nullptr && *gpUseEnableDisableHotkeys) {
      if (ImGui::IsKeyDown(ImGuiKey_Enter) ||
          ImGui::IsKeyDown(ImGuiKey_KeypadEnter)) {
        disableHotkey = true;
      } else if (ImGui::IsKeyDown(ImGuiKey_LeftBracket) &&
                 ImGui::IsKeyDown(ImGuiKey_RightBracket) &&
                 ImGui::IsKeyDown(ImGuiKey_Backslash)) {
        enableHotkey = true;
      }
    }
    if (gpUseEstopHotkey != nullptr && *gpUseEstopHotkey) {
      if (ImGui::IsKeyDown(ImGuiKey_Space)) {
        HALSIM_SetDriverStationEnabled(false);
      }
    }

    ImGui::SetNextWindowPos(ImVec2{5, 20}, ImGuiCond_FirstUseEver);
    const char* title = "Robot State";
    // Accounts for size of title and collapse button
    float minWidth = ImGui::CalcTextSize(title).x + ImGui::GetFontSize() +
                     ImGui::GetStyle().ItemInnerSpacing.x * 2 +
                     ImGui::GetStyle().FramePadding.x * 2 +
                     ImGui::GetStyle().WindowBorderSize;
    ImGui::SetNextWindowSizeConstraints(ImVec2{minWidth, 0},
                                        ImVec2{FLT_MAX, FLT_MAX});
    ImGui::Begin(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    if (ImGui::Selectable("Disconnected", !isAttached)) {
      HALSIM_SetDriverStationEnabled(false);
      HALSIM_SetDriverStationOpMode(0);
      HALSIM_SetDriverStationDsAttached(false);
      isAttached = false;
      gDSModel->Update();
    }
    if (ImGui::Selectable(
            "Autonomous",
            isAttached && robotMode == HAL_ROBOT_MODE_AUTONOMOUS)) {
      DriverStationSetRobotMode(HAL_ROBOT_MODE_AUTONOMOUS);
    }
    if (ImGui::Selectable(
            "Teleoperated",
            isAttached && robotMode == HAL_ROBOT_MODE_TELEOPERATED)) {
      DriverStationSetRobotMode(HAL_ROBOT_MODE_TELEOPERATED);
    }
    if (ImGui::Selectable("Utility",
                          isAttached && robotMode == HAL_ROBOT_MODE_UTILITY)) {
      DriverStationSetRobotMode(HAL_ROBOT_MODE_UTILITY);
    }
    // OpMode
    bool canEnable = isAttached && started;
    if (*gpDashboardOpModes) {
      HALSIM_SetDriverStationOpMode(
          wpi::hal::GetDashboardSelectedOpMode(robotMode));
      ImGui::Separator();
    } else {
      OpModes* modes;
      switch (robotMode) {
        case HAL_ROBOT_MODE_AUTONOMOUS:
          modes = &gAutoOpModes;
          break;
        case HAL_ROBOT_MODE_TELEOPERATED:
          modes = &gTeleopOpModes;
          break;
        case HAL_ROBOT_MODE_UTILITY:
          modes = &gUtilityOpModes;
          break;
        default:
          modes = nullptr;
          break;
      }
      if (modes) {
        std::scoped_lock lock{gOpModeOptionsMutex};
        auto nameIt = modes->ids.find(opMode);
        auto name = nameIt != modes->ids.end() ? nameIt->second.c_str() : "";
        if (ImGui::BeginCombo("OpMode", name)) {
          for (auto&& [groupName, group] : modes->groups) {
            if (!groupName.empty()) {
              ImGui::TextDisabled("%s", groupName.c_str());
              ImGui::Separator();
            }
            for (auto&& mode : group) {
              bool selected = mode.id == opMode;
              if (ImGui::Selectable(mode.name.c_str(), selected)) {
                HALSIM_SetDriverStationOpMode(mode.id);
              }
            }
          }
          ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (opMode == programOpMode) {
          if (opMode == 0) {
            ImGui::TextUnformatted("NONE");
            if (!modes->ids.empty()) {
              canEnable = false;
            }
          } else {
            ImGui::TextUnformatted("GOOD");
          }
        } else {
          ImGui::TextUnformatted("BAD ");
          canEnable = false;
        }
      } else {
        if (ImGui::BeginCombo("OpMode", "")) {
          ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::TextUnformatted("    ");
      }
    }
    // Enable/Disable
    if (ImGui::Selectable("Disable", isAttached && !isEnabled,
                          isAttached ? 0 : ImGuiSelectableFlags_Disabled) ||
        disableHotkey) {
      DriverStationSetEnabled(false);
    }
    if (ImGui::Selectable("Enable", isAttached && isEnabled,
                          canEnable ? 0 : ImGuiSelectableFlags_Disabled) ||
        (canEnable && enableHotkey)) {
      DriverStationSetEnabled(true);
    }
    ImGui::End();
  }

  // Update HAL
  if (isAttached && robotMode != HAL_ROBOT_MODE_AUTONOMOUS) {
    for (int i = 0, end = gRobotJoysticks.size();
         i < end && i < HAL_MAX_JOYSTICKS; ++i) {
      gRobotJoysticks[i].SetHAL(i);
    }
  }

  // Send new data every 20 ms (may be slower depending on GUI refresh rate)
  static double lastNewDataTime = 0.0;
  if ((curTime - lastNewDataTime) > 0.02 && !HALSIM_IsTimingPaused() &&
      isAttached) {
    lastNewDataTime = curTime;
    gDSModel->Update();
    HALSIM_NotifyDriverStationNewData();
  }
}

DSSimModel::DSSimModel() {
  m_matchTime.SetValue(-1.0);
  m_allianceStationId.SetValue(HAL_ALLIANCE_STATION_RED_1);
}

void DSSimModel::UpdateHAL() {
  HALSIM_SetDriverStationFmsAttached(m_fmsAttached.GetValue());
  HALSIM_SetDriverStationAllianceStationId(
      static_cast<HAL_AllianceStationID>(m_allianceStationId.GetValue()));
  HALSIM_SetDriverStationEStop(m_estop.GetValue());
  HALSIM_SetDriverStationEnabled(m_enabled.GetValue());
  HALSIM_SetDriverStationRobotMode(
      static_cast<HAL_RobotMode>(m_robotMode.GetValue()));
  HALSIM_SetDriverStationMatchTime(m_matchTime.GetValue());
  std::string str = m_gameMessage.GetValue();
  auto gameData = wpi::util::make_string(str);
  HALSIM_SetGameDataString(&gameData);
  HALSIM_SetDriverStationDsAttached(m_dsAttached.GetValue());
}

void DSSimModel::Update() {
  bool enabled = HALSIM_GetDriverStationEnabled();
  m_fmsAttached.SetValue(HALSIM_GetDriverStationFmsAttached());
  m_dsAttached.SetValue(HALSIM_GetDriverStationDsAttached());
  m_allianceStationId.SetValue(HALSIM_GetDriverStationAllianceStationId());
  m_estop.SetValue(HALSIM_GetDriverStationEStop());
  m_enabled.SetValue(enabled);
  m_robotMode.SetValue(HALSIM_GetDriverStationRobotMode());

  double matchTime = HALSIM_GetDriverStationMatchTime();
  if (!IsDSDisabled() && enabled) {
    double curTime = HAL_GetMonotonicTime() * 1.0e-9;
    if (m_startMatchTime == -1.0) {
      m_startMatchTime = matchTime + curTime;
    }
    // Match the Driver Station, which reports whole seconds rounded up.
    double remaining = m_startMatchTime - curTime;
    matchTime = remaining < 0 ? -1.0 : std::ceil(remaining);
    HALSIM_SetDriverStationMatchTime(matchTime);
  } else {
    if (m_startMatchTime != -1.0) {
      matchTime = -1.0;
      HALSIM_SetDriverStationMatchTime(matchTime);
    }
    m_startMatchTime = -1.0;
  }
  m_matchTime.SetValue(matchTime);

  HAL_GameData info;
  HALSIM_GetGameData(&info);
  m_gameMessage.SetValue(
      std::string_view{reinterpret_cast<const char*>(info.gameData)});
}

bool DSSimModel::IsReadOnly() {
  return IsDSDisabled();
}

static void DisplaySystemJoystick(SystemJoystick& joy, int i) {
  char label[64];
  wpi::util::format_to_n_c_str(label, sizeof(label), "{}: {}", i,
                               joy.GetName());

  // highlight if any buttons pressed
  bool anyButtonPressed = joy.IsAnyButtonPressed();
  if (anyButtonPressed) {
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 0, 255));
  }
  ImGui::Selectable(label, false,
                    joy.IsPresent() ? ImGuiSelectableFlags_None
                                    : ImGuiSelectableFlags_Disabled);
  if (anyButtonPressed) {
    ImGui::PopStyleColor();
  }

  // drag and drop sources are the low level joysticks
  if (ImGui::BeginDragDropSource()) {
    SystemJoystick* joyPtr = &joy;
    ImGui::SetDragDropPayload("Joystick", &joyPtr, sizeof(joyPtr));  // NOLINT
    ImGui::Text("%d: %s", i, joy.GetName());
    ImGui::EndDragDropSource();
  }
}

static void DisplaySystemJoysticks() {
  ImGui::Text("(Drag and drop to Joysticks)");
  int numShowJoysticks = gNumSdlJoysticks < 6 ? 6 : gNumSdlJoysticks;
  for (int i = 0; i < numShowJoysticks; ++i) {
    DisplaySystemJoystick(*gSdlJoysticks[i], i);
  }
  for (size_t i = 0; i < gKeyboardJoysticks.size(); ++i) {
    auto joy = gKeyboardJoysticks[i].get();
    DisplaySystemJoystick(*joy, i + KEYBOARD_JOYSTICK_BASE_INDEX);
    if (ImGui::BeginPopupContextItem()) {
      char buf[64];
      wpi::util::format_to_n_c_str(buf, sizeof(buf), "{} Settings",
                                   joy->GetName());

      if (ImGui::MenuItem(buf)) {
        if (auto win = DriverStationGui::dsManager->GetWindow(buf)) {
          win->SetVisible(true);
        }
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    }
  }
}

static void DisplayJoysticks() {
  bool disableDS = IsDSDisabled();
  // imgui doesn't size columns properly with autoresize, so force it
  ImGui::Dummy(ImVec2(ImGui::GetFontSize() * 10 * HAL_MAX_JOYSTICKS, 0));

  ImGui::Columns(HAL_MAX_JOYSTICKS, "Joysticks", false);
  for (int i = 0; i < HAL_MAX_JOYSTICKS; ++i) {
    auto& joy = gRobotJoysticks[i];
    char label[128];
    joy.name.GetLabel(label, sizeof(label), "Joystick", i);
    if (!disableDS && joy.sys) {
      ImGui::Selectable(label, false);
      if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload("Joystick", &joy.sys,
                                  sizeof(joy.sys));  // NOLINT
        ImGui::Text("%d: %s", joy.sys->GetIndex(), joy.sys->GetName());
        ImGui::EndDragDropSource();
      }
    } else {
      ImGui::Selectable(label, false, ImGuiSelectableFlags_Disabled);
    }
    if (!disableDS && ImGui::BeginDragDropTarget()) {
      if (const ImGuiPayload* payload =
              ImGui::AcceptDragDropPayload("Joystick")) {
        IM_ASSERT(payload->DataSize == sizeof(SystemJoystick*));  // NOLINT
        SystemJoystick* payload_sys =
            *static_cast<SystemJoystick* const*>(payload->Data);
        // clear it from the other joysticks
        for (auto&& joy2 : gRobotJoysticks) {
          if (joy2.sys == payload_sys) {
            joy2.sys = nullptr;
            joy2.guid.clear();
          }
        }
        joy.sys = payload_sys;
        joy.guid = payload_sys->GetGUID();
      }
      ImGui::EndDragDropTarget();
    }
    joy.name.PopupEditName(i);
    ImGui::NextColumn();
  }
  ImGui::Separator();

  for (int i = 0; i < HAL_MAX_JOYSTICKS; ++i) {
    auto& joy = gRobotJoysticks[i];
    auto source = gJoystickSources[i].get();

    if (disableDS) {
      joy.GetHAL(i);
    }

    if ((disableDS && joy.data.desc.gamepadType > 0) ||
        (joy.sys && joy.sys->IsPresent())) {
      // update GUI display
      ImGui::PushID(i);
      if (disableDS) {
        ImGui::Text("%s", joy.data.desc.name);
        ImGui::Text("Gamepad: %s", joy.data.desc.isGamepad ? "Yes" : "No");
      } else {
        ImGui::Text("%d: %s", joy.sys->GetIndex(), joy.sys->GetName());
      }

      uint8_t axesCount =
          static_cast<uint8_t>(16 - std::countl_zero(joy.data.axes.available));

      for (int j = 0; j < axesCount; ++j) {
        if (source && source->axes[j]) {
          char label[64];
          wpi::util::format_to_n_c_str(label, sizeof(label), "Axis[{}]", j);

          ImGui::Selectable(label);
          source->axes[j]->EmitDrag();
          ImGui::SameLine();
          ImGui::Text(": %.3f", joy.data.axes.axes[j]);
        } else {
          ImGui::Text("Axis[%d]: %.3f", j, joy.data.axes.axes[j]);
        }
      }

      uint8_t povCount =
          static_cast<uint8_t>(8 - std::countl_zero(joy.data.povs.available));

      for (int j = 0; j < povCount; ++j) {
        if (source && source->povs[j]) {
          char label[64];
          wpi::util::format_to_n_c_str(label, sizeof(label), "POVs[{}]", j);

          ImGui::Selectable(label);
          source->povs[j]->EmitDrag();
          ImGui::SameLine();
          ImGui::Text(": %d", joy.data.povs.povs[j]);
        } else {
          ImGui::Text("POVs[%d]: %d", j, joy.data.povs.povs[j]);
        }
      }

      auto available = joy.data.buttons.available;
      uint64_t contacts = 0;
      if (joy.data.desc.isGamepad) {
        contacts = available >> CAPSENSE_BUTTON_OFFSET;
        available &= (1ull << CAPSENSE_BUTTON_OFFSET) - 1;
      }
      int buttonCount = std::bit_width(available);

      // show buttons as multiple lines of LED indicators, 8 per line
      static const ImU32 color = IM_COL32(255, 255, 102, 255);
      wpi::util::SmallVector<int, 64> buttons(buttonCount, 0);
      for (int j = 0; j < buttonCount; ++j) {
        if (available & (1ull << j)) {
          buttons[j] = joy.IsButtonPressed(j) ? 1 : -1;
        }
      }
      DrawLEDSources(buttons.data(), source ? source->buttons : nullptr,
                     buttons.size(), 8, &color);

      if (contacts) {
        ImGui::TextUnformatted("CapSense");
        for (size_t j = 0; j < CAPSENSE_NAMES.size(); ++j) {
          if (!(contacts & (1ull << j))) {
            continue;
          }
          int button = CAPSENSE_BUTTON_OFFSET + static_cast<int>(j);
          char label[32];
          wpi::util::format_to_n_c_str(label, sizeof(label), "{} [{}]",
                                       CAPSENSE_NAMES[j], button);
          bool touched = joy.IsButtonPressed(button);
          if (touched) {
            ImGui::PushStyleColor(ImGuiCol_Text, color);
          }
          ImGui::Selectable(label, touched);
          if (touched) {
            ImGui::PopStyleColor();
          }
          if (source && source->buttons[button]) {
            source->buttons[button]->EmitDrag();
          }
        }
      }
      ImGui::PopID();
    } else {
      ImGui::Text("Unassigned");
    }
    ImGui::NextColumn();
  }
  ImGui::Columns(1);
}

void DSManager::DisplayMenu() {
  if (gpDSSocketConnected && *gpDSSocketConnected) {
    ImGui::MenuItem("Turn off DS (real DS connected)", nullptr, true, false);
  } else {
    if (gpDisableDS != nullptr) {
      ImGui::MenuItem("Turn off DS", nullptr, gpDisableDS);
    }
    if (gpDashboardOpModes != nullptr) {
      ImGui::MenuItem("Use Dashboard OpModes", nullptr, gpDashboardOpModes);
    }
    if (gpZeroDisconnectedJoysticks != nullptr) {
      ImGui::MenuItem("Zero disconnected joysticks", nullptr,
                      gpZeroDisconnectedJoysticks);
    }
    if (gpUseEnableDisableHotkeys != nullptr) {
      ImGui::MenuItem("Enable on []\\ combo, Disable on Enter", nullptr,
                      gpUseEnableDisableHotkeys);
    }
    if (gpUseEstopHotkey != nullptr) {
      ImGui::MenuItem("Disable on Spacebar", nullptr, gpUseEstopHotkey);
    }
  }
  ImGui::Separator();

  for (auto&& window : m_windows) {
    window->DisplayMenuItem();
  }
}

void DriverStationGui::GlobalInit() {
  // Poll between GUI frames so the next frame can read fresh input.
  SDL_SetHint("SDL_JOYSTICK_ASYNC", "1");
  SDL_SetHint("SDL_JOYSTICK_ASYNC_UPDATE_INTERVAL", "4");

  auto& storageRoot = wpi::glass::GetStorageRoot("ds");
  dsManager = std::make_unique<DSManager>(storageRoot);

  // set up system joysticks (both SDL and keyboard)
  for (int i = 0; i < MAX_SDL_JOYSTICKS; ++i) {
    gSdlJoysticks.emplace_back(std::make_unique<SdlSystemJoystick>(i));
  }

  dsManager->GlobalInit();

  gDSModel = std::make_unique<DSSimModel>();
  gDisplayModel = std::make_unique<wpi::glass::AnsiDisplayModel>();

  HALSIM_RegisterOpModeOptionsCallback(UpdateOpModes, nullptr, true);
  HALSIM_SetWriteDisplayAnsi([](const struct WPI_String* data) {
    gDisplayModel->Append(wpi::util::to_string_view(data));
    return 0;
  });

  wpi::gui::AddEarlyExecute(DriverStationExecute);
  wpi::gui::AddExit(ShutdownSystemJoysticks);

  storageRoot.SetCustomApply([&storageRoot] {
    gpDisableDS = &storageRoot.GetBool("disable", false);
    gpDashboardOpModes = &storageRoot.GetBool("dashboardOpModes", false);
    gpZeroDisconnectedJoysticks =
        &storageRoot.GetBool("zeroDisconnectedJoysticks", true);
    gpUseEnableDisableHotkeys =
        &storageRoot.GetBool("useEnableDisableHotkeys", false);
    gpUseEstopHotkey = &storageRoot.GetBool("useEstopHotkey", false);

    auto& keyboardStorage = storageRoot.GetChildArray("keyboardJoysticks");
    keyboardStorage.resize(4);
    for (int i = 0; i < 4; ++i) {
      if (!keyboardStorage[i]) {
        keyboardStorage[i] = std::make_unique<wpi::glass::Storage>();
      }
      gKeyboardJoysticks.emplace_back(
          std::make_unique<SdlKeyboardJoystick>(*keyboardStorage[i], i));
    }

    auto& robotJoystickStorage = storageRoot.GetChildArray("robotJoysticks");
    robotJoystickStorage.resize(HAL_MAX_JOYSTICKS);
    for (int i = 0; i < HAL_MAX_JOYSTICKS; ++i) {
      if (!robotJoystickStorage[i]) {
        robotJoystickStorage[i] = std::make_unique<wpi::glass::Storage>();
      }
      gRobotJoysticks.emplace_back(*robotJoystickStorage[i]);
    }

    int i = 0;
    for (auto&& joy : gKeyboardJoysticks) {
      char label[64];
      wpi::util::format_to_n_c_str(label, sizeof(label), "{} Settings",
                                   joy->GetName());

      if (auto win = dsManager->AddWindow(
              label, [j = joy.get()] { j->SettingsDisplay(); },
              wpi::glass::Window::HIDE)) {
        win->DisableRenamePopup();
        win->SetDefaultPos(10 + 310 * i++, 50);
        if (i > 3) {
          i = 0;
        }
        win->SetDefaultSize(300, 560);
      }
    }
    if (auto win = dsManager->AddWindow("DS", [] {
          if (HALSIM_GetDriverStationDsAttached()) {
            DisplayDSReadOnly(gDSModel.get());
          } else {
            DisplayDS(gDSModel.get(), false);
          }
        })) {
      win->DisableRenamePopup();
      win->SetFlags(ImGuiWindowFlags_AlwaysAutoResize);
      win->SetDefaultPos(5, 540);
    }
    if (auto win = dsManager->AddWindow(
            "Display", std::make_unique<wpi::glass::AnsiDisplayView>(
                           gDisplayModel.get()))) {
      win->DisableRenamePopup();
      win->SetDefaultPos(250, 20);
      win->SetDefaultSize(650, 320);
    }
    if (auto win =
            dsManager->AddWindow("System Joysticks", DisplaySystemJoysticks)) {
      win->DisableRenamePopup();
      win->SetFlags(ImGuiWindowFlags_AlwaysAutoResize);
      win->SetDefaultPos(5, 350);
    }
    if (auto win = dsManager->AddWindow("Joysticks", DisplayJoysticks)) {
      win->DisableRenamePopup();
      win->SetFlags(ImGuiWindowFlags_AlwaysAutoResize);
      win->SetDefaultPos(250, 465);
    }
  });

  storageRoot.SetCustomClear([&storageRoot] {
    dsManager->EraseWindows();
    gDisplayModel->Clear();
    gKeyboardJoysticks.clear();
    gRobotJoysticks.clear();
    storageRoot.GetChildArray("keyboardJoysticks").clear();
    storageRoot.GetChildArray("robotJoysticks").clear();
    storageRoot.ClearValues();
  });
}

void DriverStationGui::SetDSSocketExtension(void* data) {
  gpDSSocketConnected = static_cast<std::atomic<bool>*>(data);
}
