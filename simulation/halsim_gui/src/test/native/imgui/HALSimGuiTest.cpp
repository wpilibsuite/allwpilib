// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string_view>

#include <imgui.h>
#include <imgui_test_engine/imgui_te_context.h>
#include <implot.h>

#include "wpi/gui/test/GuiTestEngineRunner.hpp"
#include "wpi/hal/Extensions.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/Main.h"
#include "wpi/halsim/gui/HALSimGuiExt.hpp"

extern "C" int HALSIM_InitExtension(void);

namespace halsimgui {
void SetTestStorageDir(std::string_view saveDir);
}  // namespace halsimgui

namespace {
bool gMenuDrawn = false;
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
}
}  // namespace

int main(int argc, char** argv) {
  return wpi::gui::test::RunTestApp("halsim_gui", RunHALSimGui,
                                    RegisterHALSimGuiTests, argc, argv);
}
