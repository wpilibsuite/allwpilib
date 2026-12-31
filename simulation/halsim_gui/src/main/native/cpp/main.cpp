// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/Main.h"

#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

#include <imgui.h>
#include <implot.h>

#include "AddressableLEDGui.hpp"
#include "AlertSimGui.hpp"
#include "AnalogInputSimGui.hpp"
#include "DIOSimGui.hpp"
#include "DriverStationGui.hpp"
#include "IMUSimGui.hpp"
#include "NetworkTablesSimGui.hpp"
#include "PCMSimGui.hpp"
#include "PHSimGui.hpp"
#include "PWMSimGui.hpp"
#include "PowerDistributionSimGui.hpp"
#include "QuadratureEncoderSimGui.hpp"
#include "SystemcoreSimGui.hpp"
#include "TimingGui.hpp"
#include "wpi/glass/Context.hpp"
#include "wpi/glass/ContextInternal.hpp"
#include "wpi/glass/Storage.hpp"
#include "wpi/glass/hardware/Pneumatic.hpp"
#include "wpi/glass/other/Plot.hpp"
#ifdef RUNNING_IMGUI_TESTS
#include "wpi/gui/test/GuiTestEngineRunner.hpp"
#endif
#include "wpi/gui/wpigui.hpp"
#include "wpi/hal/Extensions.h"
#include "wpi/halsim/gui/HALSimGui.hpp"
#include "wpi/halsim/gui/HALSimGuiExt.hpp"
#include "wpi/halsim/gui/SimDeviceGui.hpp"

using namespace halsimgui;

namespace gui = wpi::gui;

static std::unique_ptr<wpi::glass::PlotProvider> gPlotProvider;
static bool gAbout = false;
#ifdef RUNNING_IMGUI_TESTS
static std::string gTestStorageDir;
#endif

static void SetTimestampDisplayMode(wpi::glass::TimestampDisplayMode mode,
                                    std::string_view storageMode) {
  auto ctx = wpi::glass::gContext;
  ctx->timestampDisplayMode = mode;
  ctx->timestampDisplayModeStorage = storageMode;
}

static void DisplayTimestampMenu() {
  if (ImGui::BeginMenu("Timestamp Display")) {
    auto mode = wpi::glass::gContext->timestampDisplayMode;
    bool selected = mode == wpi::glass::TimestampDisplayMode::LOCAL;
    if (ImGui::MenuItem("Actual Time", nullptr, &selected)) {
      SetTimestampDisplayMode(wpi::glass::TimestampDisplayMode::LOCAL,
                              wpi::glass::TIMESTAMP_DISPLAY_MODE_LOCAL);
    }
    selected = mode == wpi::glass::TimestampDisplayMode::SERVER_ZERO_START;
    if (ImGui::MenuItem("Program Start = 0", nullptr, &selected)) {
      SetTimestampDisplayMode(
          wpi::glass::TimestampDisplayMode::SERVER_ZERO_START,
          wpi::glass::TIMESTAMP_DISPLAY_MODE_SERVER_ZERO_START);
    }
    ImGui::EndMenu();
  }
}

#ifdef RUNNING_IMGUI_TESTS
namespace halsimgui {
void SetTestStorageDir(std::string_view saveDir) {
  gTestStorageDir = saveDir;
}
}  // namespace halsimgui
#endif

extern "C" {
#if defined(WIN32) || defined(_WIN32)
__declspec(dllexport)
#endif
int HALSIM_InitExtension(void) {
  std::puts("Simulator GUI Initializing.");

  gui::CreateContext();
  wpi::glass::CreateContext();

  wpi::glass::SetStorageName("simgui");
#ifdef RUNNING_IMGUI_TESTS
  wpi::glass::SetStorageDir(gTestStorageDir);
  wpi::gui::test::InstallTestEngineHooks();
#endif
  wpi::glass::AddWorkspaceInit([] {
    if (wpi::glass::gContext->timestampDisplayMode ==
        wpi::glass::TimestampDisplayMode::SERVER) {
      SetTimestampDisplayMode(wpi::glass::TimestampDisplayMode::LOCAL,
                              wpi::glass::TIMESTAMP_DISPLAY_MODE_LOCAL);
    }
  });

  gui::AddInit([] { ImGui::GetIO().ConfigDockingWithShift = true; });

  HAL_RegisterExtension(
      HALSIMGUI_EXT_GETIMGUIALLOCATORFUNCTIONS,
      reinterpret_cast<void*>(static_cast<GetImguiAllocatorFunctionsFn>(
          &ImGui::GetAllocatorFunctions)));
  HAL_RegisterExtension(HALSIMGUI_EXT_ADDGUIINIT,
                        reinterpret_cast<void*>((AddGuiInitFn)&AddGuiInit));
  HAL_RegisterExtension(
      HALSIMGUI_EXT_ADDGUILATEEXECUTE,
      reinterpret_cast<void*>((AddGuiLateExecuteFn)&AddGuiLateExecute));
  HAL_RegisterExtension(
      HALSIMGUI_EXT_ADDGUIEARLYEXECUTE,
      reinterpret_cast<void*>((AddGuiEarlyExecuteFn)&AddGuiEarlyExecute));
  HAL_RegisterExtension(HALSIMGUI_EXT_ADDMAINMENU,
                        reinterpret_cast<void*>((AddMainMenuFn)&AddMainMenu));
  HAL_RegisterExtension(HALSIMGUI_EXT_GUIEXIT,
                        reinterpret_cast<void*>((GuiExitFn)&GuiExit));
  HAL_RegisterExtension(
      HALSIMGUI_EXT_GETGUICONTEXT,
      reinterpret_cast<void*>((GetGuiContextFn)&gui::GetCurrentContext));
  HAL_RegisterExtension(HALSIMGUI_EXT_GETGLASSCONTEXT,
                        reinterpret_cast<void*>(
                            (GetGlassContextFn)&wpi::glass::GetCurrentContext));

  HALSimGui::GlobalInit();
  DriverStationGui::GlobalInit();
  gPlotProvider = std::make_unique<wpi::glass::PlotProvider>(
      wpi::glass::GetStorageRoot().GetChild("Plot"));
  gPlotProvider->GlobalInit();

  // These need to initialize first
  QuadratureEncoderSimGui::Initialize();
  SimDeviceGui::Initialize();

  AddressableLEDGui::Initialize();
  AnalogInputSimGui::Initialize();
  AlertSimGui::Initialize();
  DIOSimGui::Initialize();
  IMUSimGui::Initialize();
  NetworkTablesSimGui::Initialize();
  PCMSimGui::Initialize();
  PowerDistributionSimGui::Initialize();
  PWMSimGui::Initialize();
  PHSimGui::Initialize();
  SystemcoreSimGui::Initialize();
  TimingGui::Initialize();

  HALSimGui::halProvider->RegisterModel(
      "AllPneumaticControls",
      [] {
        return PCMSimGui::PCMsAnyInitialized() || PHSimGui::PHsAnyInitialized();
      },
      [] {
        return std::make_unique<wpi::glass::AllPneumaticControlsModel>(
            PCMSimGui::GetPCMsModel(), PHSimGui::GetPHsModel());
      });

  HALSimGui::halProvider->RegisterView(
      "Solenoids", "AllPneumaticControls",
      [](wpi::glass::Model* model) {
        auto pneumaticModel =
            static_cast<wpi::glass::AllPneumaticControlsModel*>(model);
        return PCMSimGui::PCMsAnySolenoids(pneumaticModel->pcms.get()) ||
               PHSimGui::PHsAnySolenoids(pneumaticModel->phs.get());
      },
      [](wpi::glass::Window* win, wpi::glass::Model* model) {
        win->SetFlags(ImGuiWindowFlags_AlwaysAutoResize);
        win->SetDefaultPos(290, 20);
        return wpi::glass::MakeFunctionView([=] {
          auto pneumaticModel =
              static_cast<wpi::glass::AllPneumaticControlsModel*>(model);
          wpi::glass::DisplayPneumaticControlsSolenoids(
              pneumaticModel->pcms.get(),
              HALSimGui::halProvider->AreOutputsEnabled());
          wpi::glass::DisplayPneumaticControlsSolenoids(
              pneumaticModel->phs.get(),
              HALSimGui::halProvider->AreOutputsEnabled());
        });
      });

  HALSimGui::mainMenu.AddMainMenu([] {
    if (ImGui::BeginMenu("View")) {
      DisplayTimestampMenu();
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Hardware")) {
      HALSimGui::halProvider->DisplayMenu();
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("NetworkTables")) {
      NetworkTablesSimGui::DisplayMenu();
      ImGui::Separator();
      HALSimGui::ntProvider->DisplayMenu();
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("DS")) {
      DriverStationGui::dsManager->DisplayMenu();
      AlertSimGui::DisplayMenu();
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Plot")) {
      bool paused = gPlotProvider->IsPaused();
      if (ImGui::MenuItem("Pause All Plots", nullptr, &paused)) {
        gPlotProvider->SetPaused(paused);
      }
      ImGui::Separator();
      gPlotProvider->DisplayMenu();
      ImGui::EndMenu();
    }
    if (HALSimGui::manager->GetNumWindows() > 0 && ImGui::BeginMenu("Window")) {
      HALSimGui::manager->DisplayMenu();
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Info")) {
      if (ImGui::MenuItem("About")) {
        gAbout = true;
      }
      ImGui::EndMenu();
    }
  });

  gui::AddLateExecute([] {
    if (gAbout) {
      ImGui::OpenPopup("About");
      gAbout = false;
    }
    if (ImGui::BeginPopupModal("About")) {
      ImGui::Text("Robot Simulation");
      ImGui::Separator();
      gui::EmitRendererInfo();
      ImGui::Separator();
      ImGui::Text("Save location: %s", wpi::glass::GetStorageDir().c_str());
      ImGui::Text("%.3f ms/frame (%.1f FPS)",
                  1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
      if (ImGui::Button("Close")) {
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    }
  });

  if (!gui::Initialize("Robot Simulation", 1280, 720,
                       gui::RendererPreference::PREFER_3D,
                       ImGuiConfigFlags_DockingEnable)) {
    return 0;
  }
  HAL_RegisterExtension(
      HALSIMGUI_EXT_GETIMGUICONTEXT,
      reinterpret_cast<void*>((GetImguiContextFn)&ImGui::GetCurrentContext));
  HAL_RegisterExtension(
      HALSIMGUI_EXT_GETIMPLOTCONTEXT,
      reinterpret_cast<void*>((GetImPlotContextFn)&ImPlot::GetCurrentContext));
  HAL_RegisterExtensionListener(
      nullptr, [](void*, const char* name, void* data) {
        if (std::string_view{name} == "ds_socket") {
          DriverStationGui::SetDSSocketExtension(data);
        }
      });
  HAL_SetMain(
      nullptr,
      [](void*) {
        gui::Main();
        gPlotProvider.reset();
        wpi::glass::DestroyContext();
        gui::DestroyContext();
      },
      [](void*) { gui::Exit(); });
  std::puts("Simulator GUI Initialized!");

  return 0;
}
}  // extern "C"
