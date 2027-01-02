// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <atomic>
#include <string_view>

#include <imgui.h>
#include <imgui_test_engine/imgui_te_context.h>
#include <implot.h>

#include "wpi/glass/DataSource.hpp"
#include "wpi/gui/test/GuiTestEngineRunner.hpp"
#include "wpi/hal/Extensions.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/Main.h"
#include "wpi/hal/simulation/DriverStationData.h"
#include "wpi/halsim/gui/HALSimGuiExt.hpp"

extern "C" int HALSIM_InitExtension(void);

namespace halsimgui {
void SetTestStorageDir(std::string_view saveDir);
}  // namespace halsimgui

namespace {
bool gMenuDrawn = false;
std::atomic<bool> gDSConnected{false};
halsimgui::GetImguiAllocatorFunctionsFn gGetAllocators = nullptr;
halsimgui::GetImPlotContextFn gGetImPlotContext = nullptr;

void RunHALSimGui(std::string_view saveDir) {
  HAL_Initialize();
  HAL_RegisterExtensionListener(nullptr, [](void*, const char* name,
                                            void* data) {
    std::string_view hook{name};
    if (hook == HALSIMGUI_EXT_ADDMAINMENU) {
      auto addMenu = reinterpret_cast<halsimgui::AddMainMenuFn>(data);
      addMenu([] { gMenuDrawn = true; });
    } else if (hook == HALSIMGUI_EXT_GETIMGUIALLOCATORFUNCTIONS) {
      gGetAllocators =
          reinterpret_cast<halsimgui::GetImguiAllocatorFunctionsFn>(data);
    } else if (hook == HALSIMGUI_EXT_GETIMPLOTCONTEXT) {
      gGetImPlotContext = reinterpret_cast<halsimgui::GetImPlotContextFn>(data);
    }
  });
  halsimgui::SetTestStorageDir(saveDir);
  HALSIM_InitExtension();
  HAL_RegisterExtension("ds_socket", &gDSConnected);
  if (HAL_HasMain()) {
    HAL_RunMain();
  }
}

void RegisterHALSimGuiTests(ImGuiTestEngine* engine) {
  ImGuiTest* test = IM_REGISTER_TEST(engine, "halsim_gui", "default_windows");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    ctx->Yield(3);
    IM_CHECK(ctx->WindowInfo("DS").ID != 0);
    IM_CHECK(ctx->WindowInfo("Display").ID != 0);
    IM_CHECK(ctx->WindowInfo("System Joysticks").ID != 0);
    IM_CHECK(ctx->WindowInfo("Joysticks").ID != 0);
    IM_CHECK(ctx->WindowInfo("NetworkTables").ID != 0);
  };

  test = IM_REGISTER_TEST(engine, "halsim_gui", "extension_hooks");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    ctx->Yield();
    IM_CHECK(gMenuDrawn);
    IM_CHECK(gGetImPlotContext != nullptr);
    IM_CHECK(gGetImPlotContext() != nullptr);
    IM_CHECK(gGetImPlotContext() == ImPlot::GetCurrentContext());
    IM_CHECK(gGetAllocators != nullptr);
    ImGuiMemAllocFunc alloc, hostAlloc;
    ImGuiMemFreeFunc free, hostFree;
    void *userData, *hostUserData;
    gGetAllocators(&alloc, &free, &userData);
    ImGui::GetAllocatorFunctions(&hostAlloc, &hostFree, &hostUserData);
    IM_CHECK(alloc == hostAlloc);
    IM_CHECK(free == hostFree);
    IM_CHECK(userData == hostUserData);
  };

  test = IM_REGISTER_TEST(engine, "halsim_gui", "gamepad_capsense");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    // Feed the GUI the same sparse button masks as the Driver Station.
    gDSConnected = true;
    HAL_JoystickDescriptor desc{
        .isGamepad = 1, .gamepadType = 1, .name = "Virtual Gamepad"};
    HALSIM_SetJoystickDescriptor(0, &desc);
    HAL_JoystickButtons buttons{};
    buttons.available = 0xffffffull | (0xfull << 60);
    buttons.buttons = (1ull << 60) | (1ull << 63);
    HALSIM_SetJoystickButtons(0, &buttons);
    ctx->Yield(3);

    ctx->SetRef("Joysticks");
    IM_CHECK(ctx->ItemExists("$$0/Left Stick [60]"));
    IM_CHECK(ctx->ItemExists("$$0/Right Stick [61]"));
    IM_CHECK(ctx->ItemExists("$$0/Left Grip [62]"));
    IM_CHECK(ctx->ItemExists("$$0/Right Grip [63]"));
    IM_CHECK(wpi::glass::DataSource::Find("Joystick[0] Button[0]"));
    IM_CHECK(!wpi::glass::DataSource::Find("Joystick[0] Button[59]"));
    auto* grip = static_cast<wpi::glass::BooleanSource*>(
        wpi::glass::DataSource::Find("Joystick[0] Button[63]"));
    IM_CHECK(grip && grip->GetValue());

    buttons.buttons = 0;
    HALSIM_SetJoystickButtons(0, &buttons);
    HALSIM_NotifyDriverStationNewData();
    IM_CHECK(!grip->GetValue());

    // Change the available contacts without changing the highest button.
    buttons.available = 0xffffffull | (1ull << 61) | (1ull << 63);
    HALSIM_SetJoystickButtons(0, &buttons);
    // Let the test engine expire the previous frame's item information.
    ctx->Yield(3);
    IM_CHECK(!ctx->ItemExists("$$0/Left Stick [60]"));
    IM_CHECK(ctx->ItemExists("$$0/Right Stick [61]"));
    IM_CHECK(!wpi::glass::DataSource::Find("Joystick[0] Button[60]"));
    IM_CHECK(wpi::glass::DataSource::Find("Joystick[0] Button[61]"));
    gDSConnected = false;
    ctx->Yield();
  };
}
}  // namespace

int main(int argc, char** argv) {
  return wpi::gui::test::RunTestApp("halsim_gui", RunHALSimGui,
                                    RegisterHALSimGuiTests, argc, argv);
}
