// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <functional>

struct ImGuiContext;
struct ImPlotContext;

namespace wpi::glass {
class Context;
}  // namespace wpi::glass

namespace wpi::gui {
struct Context;
}  // namespace wpi::gui

namespace halsimgui {

// These functions can be used to hook into the GUI, and can be accessed
// via HAL_RegisterExtensionListener

#define HALSIMGUI_EXT_ADDGUIINIT "halsimgui::AddGuiInit"
using AddGuiInitFn = void (*)(std::function<void()> initialize);

#define HALSIMGUI_EXT_ADDGUILATEEXECUTE "halsimgui::AddGuiLateExecute"
using AddGuiLateExecuteFn = void (*)(std::function<void()> execute);

#define HALSIMGUI_EXT_ADDGUIEARLYEXECUTE "halsimgui::AddGuiEarlyExecute"
using AddGuiEarlyExecuteFn = void (*)(std::function<void()> execute);

#define HALSIMGUI_EXT_ADDMAINMENU "halsimgui::AddMainMenu"
using AddMainMenuFn = void (*)(std::function<void()> menu);

#define HALSIMGUI_EXT_GUIEXIT "halsimgui::GuiExit"
using GuiExitFn = void (*)();

#define HALSIMGUI_EXT_GETIMGUICONTEXT "halsimgui::GetImguiContext"
using GetImguiContextFn = ImGuiContext* (*)();

#define HALSIMGUI_EXT_GETIMGUIALLOCATORFUNCTIONS \
  "halsimgui::GetImguiAllocatorFunctions"
using ImguiAllocFn = void* (*)(std::size_t size, void* userData);
using ImguiFreeFn = void (*)(void* ptr, void* userData);
/**
 * Gets the host's ImGui allocators. Plugins with their own copy of ImGui
 * should pass all three values to ImGui::SetAllocatorFunctions() before
 * their first ImGui allocation and keep them installed through teardown.
 *
 * @param[out] allocFunc allocation function.
 * @param[out] freeFunc deallocation function.
 * @param[out] userData opaque pointer passed to both functions.
 */
using GetImguiAllocatorFunctionsFn = void (*)(ImguiAllocFn* allocFunc,
                                              ImguiFreeFn* freeFunc,
                                              void** userData);

#define HALSIMGUI_EXT_GETIMPLOTCONTEXT "halsimgui::GetImPlotContext"
using GetImPlotContextFn = ImPlotContext* (*)();

#define HALSIMGUI_EXT_GETGUICONTEXT "halsimgui::GetGuiContext"
using GetGuiContextFn = wpi::gui::Context* (*)();

#define HALSIMGUI_EXT_GETGLASSCONTEXT "halsimgui::GetGlassContext"
using GetGlassContextFn = wpi::glass::Context* (*)();

}  // namespace halsimgui
