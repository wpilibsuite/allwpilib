// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <imgui.h>
#include <imgui_DroidSans.h>
#include <imgui_FiraCodeRetina.h>
#include <imgui_FontAwesomeSolid.h>
#include <imgui_ProggyDotted.h>
#include <imgui_RobotoBold.h>
#include <imgui_RobotoCondensedBold.h>
#include <imgui_RobotoCondensedLight.h>
#include <imgui_RobotoCondensedRegular.h>
#include <imgui_RobotoLight.h>
#include <imgui_RobotoRegular.h>
#include <imgui_internal.h>
#include <implot.h>

#include "wpi/gui/wpigui.hpp"
#include "wpi/gui/wpigui_internal.hpp"

namespace wpi::gui {

static void* IniReadOpen(ImGuiContext* ctx, ImGuiSettingsHandler* handler,
                         const char* name) {
  if (std::strcmp(name, "GLOBAL") != 0) {
    return nullptr;
  }
  return static_cast<SavedSettings*>(gContext);
}

static void IniReadLine(ImGuiContext* ctx, ImGuiSettingsHandler* handler,
                        void* entry, const char* lineStr) {
  auto impl = static_cast<SavedSettings*>(entry);
  const char* value = std::strchr(lineStr, '=');
  if (!value) {
    return;
  }
  ++value;
  int num = std::atoi(value);
  if (std::strncmp(lineStr, "width=", 6) == 0) {
    impl->width = num;
    impl->loadedWidthHeight = true;
  } else if (std::strncmp(lineStr, "height=", 7) == 0) {
    impl->height = num;
    impl->loadedWidthHeight = true;
  } else if (std::strncmp(lineStr, "maximized=", 10) == 0) {
    impl->maximized = num;
  } else if (std::strncmp(lineStr, "xpos=", 5) == 0) {
    impl->xPos = num;
  } else if (std::strncmp(lineStr, "ypos=", 5) == 0) {
    impl->yPos = num;
  } else if (std::strncmp(lineStr, "userScaling=", 12) == 0) {
    impl->userScale = num;
  } else if (std::strncmp(lineStr, "style=", 6) == 0) {
    impl->style = num;
  } else if (std::strncmp(lineStr, "font=", 5) == 0) {
    impl->defaultFontName = &lineStr[5];
  } else if (std::strncmp(lineStr, "fps=", 4) == 0) {
    impl->fps = num;
  }
}

static void IniWriteAll(ImGuiContext* ctx, ImGuiSettingsHandler* handler,
                        ImGuiTextBuffer* out_buf) {
  if (!gContext) {
    return;
  }
  out_buf->appendf(
      "[MainWindow][GLOBAL]\nwidth=%d\nheight=%d\nmaximized=%d\n"
      "xpos=%d\nypos=%d\nuserScaling=%d\nstyle=%d\nfont=%s\nfps=%d\n\n",
      gContext->width, gContext->height, gContext->maximized ? 1 : 0,
      gContext->xPos, gContext->yPos, gContext->userScale, gContext->style,
      gContext->defaultFontName.c_str(), gContext->fps);
}

void CreateContext() {
  gContext = new Context;
  AddDefaultFont("Proggy Dotted",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontProggyDotted(io, size, cfg);
                 });
  AddDefaultFont("Droid Sans",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontDroidSans(io, size, cfg);
                 });
  AddDefaultFont("Fira Code Retina",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontFiraCodeRetina(io, size, cfg);
                 });
  AddDefaultFont("Roboto Light",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontRobotoLight(io, size, cfg);
                 });
  AddDefaultFont("Roboto Regular",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontRobotoRegular(io, size, cfg);
                 });
  AddDefaultFont("Roboto Bold",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontRobotoBold(io, size, cfg);
                 });
  AddDefaultFont("Roboto Condensed Light",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontRobotoCondensedLight(io, size, cfg);
                 });
  AddDefaultFont("Roboto Condensed Regular",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontRobotoCondensedRegular(io, size, cfg);
                 });
  AddDefaultFont("Roboto Condensed Bold",
                 [](ImGuiIO& io, float size, const ImFontConfig* cfg) {
                   return ImGui::AddFontRobotoCondensedBold(io, size, cfg);
                 });
}

ImFont* Context::FontMaker::GetFont() const {
  if (!font) {
    auto& io = ImGui::GetIO();

    ImFontConfig cfg;
    std::snprintf(cfg.Name, sizeof(cfg.Name), "%s", name.c_str());
    font = func(io, 0, &cfg);

    // Merge font awesome solid
    ImFontConfig icons_cfg;
    icons_cfg.MergeMode = true;
    icons_cfg.PixelSnapH = true;
    ImGui::AddFontFontAwesomeSolid(io, 0, &icons_cfg);
  }
  return font;
}

bool SetDefaultFontByName(const std::string& name) {
  for (auto&& makeFont : gContext->makeFonts) {
    if (makeFont.GetName() == name) {
      ImGui::GetIO().FontDefault = makeFont.GetFont();
      gContext->defaultFontName = makeFont.GetName();
      return true;
    }
  }
  return false;
}

void LoadDefaultFont() {
  if (!SetDefaultFontByName(gContext->defaultFontName) &&
      !gContext->makeFonts.empty()) {
    auto& makeFont = gContext->makeFonts.front();
    ImGui::GetIO().FontDefault = makeFont.GetFont();
    gContext->defaultFontName = makeFont.GetName();
  }
}

void InitializeImGui(ImGuiConfigFlags configFlags) {
  // Setup Dear ImGui context
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= configFlags;

  // Hook ini handler to save settings
  ImGuiSettingsHandler iniHandler;
  iniHandler.TypeName = "MainWindow";
  iniHandler.TypeHash = ImHashStr(iniHandler.TypeName);
  iniHandler.ReadOpenFn = IniReadOpen;
  iniHandler.ReadLineFn = IniReadLine;
  iniHandler.WriteAllFn = IniWriteAll;
  ImGui::GetCurrentContext()->SettingsHandlers.push_back(iniHandler);

  if (gContext->loadSettings) {
    gContext->loadSettings();
    io.IniFilename = nullptr;
  } else {
    io.IniFilename = gContext->iniPath.c_str();
  }

  for (auto&& initialize : gContext->initializers) {
    if (initialize) {
      initialize();
    }
  }

  // Load INI file
  if (gContext->loadIniSettings) {
    gContext->loadIniSettings();
  } else if (io.IniFilename) {
    ImGui::LoadIniSettingsFromDisk(io.IniFilename);
  }
}

void UpdateFontScale(float windowScale) {
  float uiScale = gContext->userScale / 100.0 * windowScale;
  if (uiScale < 0.5) {
    uiScale = 0.5;
  }
  ImGui::GetStyle().FontSizeBase = 13;
  ImGui::GetStyle().FontScaleDpi = uiScale;

  // ImGui never scales style metrics itself, so rebuild them on a zoom
  // change; otherwise the text grows inside boxes that stay put.
  if (uiScale != gContext->styleScale) {
    gContext->styleScale = uiScale;
    SetStyle(static_cast<Style>(gContext->style));
  }
}

void BuildImGuiFrame() {
  // Start the Dear ImGui frame
  ImGui::NewFrame();

  for (size_t i = 0; i < gContext->earlyExecutors.size(); ++i) {
    auto& execute = gContext->earlyExecutors[i];
    if (execute) {
      execute();
    }
  }

  for (size_t i = 0; i < gContext->lateExecutors.size(); ++i) {
    auto& execute = gContext->lateExecutors[i];
    if (execute) {
      execute();
    }
  }

  // Rendering
  ImGui::Render();
}

static void AppendCoalescedMouseMotionWheelEvents(
    ImVector<ImGuiInputEvent>& output, const ImGuiInputEvent* begin,
    const ImGuiInputEvent* end, int maxTrickledSegments, bool* changed) {
  // Count contiguous runs of mouse position and wheel events. ImGui already
  // processes repeated events of the same type in one frame, but alternating
  // runs are what get trickled across frames.
  int segments = 0;
  ImGuiInputEventType lastType = ImGuiInputEventType_None;
  for (const ImGuiInputEvent* event = begin; event != end; ++event) {
    if (event->Type != lastType) {
      ++segments;
      lastType = event->Type;
    }
  }

  if (segments <= maxTrickledSegments) {
    for (const ImGuiInputEvent* event = begin; event != end; ++event) {
      output.push_back(*event);
    }
    return;
  }

  *changed = true;

  // Preserve the coarse ordering ImGui needs to target wheel input: the latest
  // cursor position before scrolling, the summed wheel delta, and the latest
  // cursor position after scrolling. Button, key, text, and other events split
  // mouse groups before this point, so transition trickling remains intact.
  ImGuiInputEvent motionBeforeWheel;
  ImGuiInputEvent wheel;
  ImGuiInputEvent motionAfterWheel;
  bool hasMotionBeforeWheel = false;
  bool hasWheel = false;
  bool hasMotionAfterWheel = false;

  for (const ImGuiInputEvent* event = begin; event != end; ++event) {
    if (event->Type == ImGuiInputEventType_MousePos) {
      if (hasWheel) {
        motionAfterWheel = *event;
        hasMotionAfterWheel = true;
      } else {
        motionBeforeWheel = *event;
        hasMotionBeforeWheel = true;
      }
    } else if (hasWheel) {
      wheel.MouseWheel.WheelX += event->MouseWheel.WheelX;
      wheel.MouseWheel.WheelY += event->MouseWheel.WheelY;
      wheel.MouseWheel.MouseSource = event->MouseWheel.MouseSource;
    } else {
      wheel = *event;
      hasWheel = true;
    }
  }

  if (hasWheel) {
    if (hasMotionBeforeWheel) {
      output.push_back(motionBeforeWheel);
    }
    output.push_back(wheel);
    if (hasMotionAfterWheel) {
      output.push_back(motionAfterWheel);
    }
  } else if (hasMotionBeforeWheel) {
    output.push_back(motionBeforeWheel);
  }
}

void CoalesceQueuedMouseMotionWheelEvents(double framePeriod) {
  ImGuiContext* context = ImGui::GetCurrentContext();
  if (!context) {
    return;
  }

  ImVector<ImGuiInputEvent>& queue = context->InputEventsQueue;
  ImVector<ImGuiInputEvent> coalesced;
  coalesced.reserve(queue.Size);

  // ImGui trickles alternating mouse motion and wheel inputs across frames to
  // preserve ordering. That is usually useful, but a high-rate scroll wheel
  // plus mouse movement can create enough alternating segments for the GUI to
  // lag behind visible input. Keep exact ordering while the backlog is small,
  // then coalesce once the queued mouse-only stream would take noticeably long
  // to trickle at the measured frame rate.
  constexpr int FALLBACK_MOUSE_MOTION_WHEEL_FPS = 30;
  constexpr int COALESCED_MOUSE_MOTION_WHEEL_SEGMENTS = 3;
  constexpr int MAX_MOUSE_MOTION_WHEEL_TRICKLE_LATENCY_MS = 150;

  if (framePeriod <= 0.0) {
    framePeriod = 1.0 / FALLBACK_MOUSE_MOTION_WHEEL_FPS;
  }
  int maxTrickledSegments =
      static_cast<int>(MAX_MOUSE_MOTION_WHEEL_TRICKLE_LATENCY_MS / 1000.0 /
                       framePeriod) +
      1;
  maxTrickledSegments =
      std::max(COALESCED_MOUSE_MOTION_WHEEL_SEGMENTS, maxTrickledSegments);
  bool changed = false;

  // Only coalesce contiguous mouse motion/wheel groups. Other input events stay
  // as ordering barriers so quick clicks, shortcuts, and text editing keep
  // ImGui's normal trickling behavior.
  for (int i = 0; i < queue.Size;) {
    if (queue[i].Type != ImGuiInputEventType_MousePos &&
        queue[i].Type != ImGuiInputEventType_MouseWheel) {
      coalesced.push_back(queue[i]);
      ++i;
      continue;
    }

    int groupStart = i;
    do {
      ++i;
    } while (i < queue.Size &&
             (queue[i].Type == ImGuiInputEventType_MousePos ||
              queue[i].Type == ImGuiInputEventType_MouseWheel));

    AppendCoalescedMouseMotionWheelEvents(coalesced, queue.Data + groupStart,
                                          queue.Data + i, maxTrickledSegments,
                                          &changed);
  }

  if (changed) {
    queue.swap(coalesced);
  }
}

// https://github.com/ocornut/imgui/issues/707#issuecomment-917151020
static void StyleColorsDeepDark() {
  ImVec4* colors = ImGui::GetStyle().Colors;
  colors[ImGuiCol_Text] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
  colors[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
  colors[ImGuiCol_WindowBg] = ImVec4(0.10f, 0.10f, 0.10f, 1.00f);
  colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
  colors[ImGuiCol_PopupBg] = ImVec4(0.19f, 0.19f, 0.19f, 0.92f);
  colors[ImGuiCol_Border] = ImVec4(0.19f, 0.19f, 0.19f, 0.29f);
  colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.24f);
  colors[ImGuiCol_FrameBg] = ImVec4(0.05f, 0.05f, 0.05f, 0.54f);
  colors[ImGuiCol_FrameBgHovered] = ImVec4(0.19f, 0.19f, 0.19f, 0.54f);
  colors[ImGuiCol_FrameBgActive] = ImVec4(0.20f, 0.22f, 0.23f, 1.00f);
  colors[ImGuiCol_TitleBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
  colors[ImGuiCol_TitleBgActive] = ImVec4(0.06f, 0.06f, 0.06f, 1.00f);
  colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
  colors[ImGuiCol_MenuBarBg] = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
  colors[ImGuiCol_ScrollbarBg] = ImVec4(0.05f, 0.05f, 0.05f, 0.54f);
  colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.34f, 0.34f, 0.34f, 0.54f);
  colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.40f, 0.40f, 0.40f, 0.54f);
  colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.56f, 0.56f, 0.56f, 0.54f);
  colors[ImGuiCol_CheckMark] = ImVec4(0.33f, 0.67f, 0.86f, 1.00f);
  colors[ImGuiCol_SliderGrab] = ImVec4(0.34f, 0.34f, 0.34f, 0.54f);
  colors[ImGuiCol_SliderGrabActive] = ImVec4(0.56f, 0.56f, 0.56f, 0.54f);
  colors[ImGuiCol_Button] = ImVec4(0.05f, 0.05f, 0.05f, 0.54f);
  colors[ImGuiCol_ButtonHovered] = ImVec4(0.19f, 0.19f, 0.19f, 0.54f);
  colors[ImGuiCol_ButtonActive] = ImVec4(0.20f, 0.22f, 0.23f, 1.00f);
  colors[ImGuiCol_Header] = ImVec4(0.00f, 0.00f, 0.00f, 0.52f);
  colors[ImGuiCol_HeaderHovered] = ImVec4(0.00f, 0.00f, 0.00f, 0.36f);
  colors[ImGuiCol_HeaderActive] = ImVec4(0.20f, 0.22f, 0.23f, 0.33f);
  colors[ImGuiCol_Separator] = ImVec4(0.28f, 0.28f, 0.28f, 0.29f);
  colors[ImGuiCol_SeparatorHovered] = ImVec4(0.44f, 0.44f, 0.44f, 0.29f);
  colors[ImGuiCol_SeparatorActive] = ImVec4(0.40f, 0.44f, 0.47f, 1.00f);
  colors[ImGuiCol_ResizeGrip] = ImVec4(0.28f, 0.28f, 0.28f, 0.29f);
  colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.44f, 0.44f, 0.44f, 0.29f);
  colors[ImGuiCol_ResizeGripActive] = ImVec4(0.40f, 0.44f, 0.47f, 1.00f);
  colors[ImGuiCol_Tab] = ImVec4(0.00f, 0.00f, 0.00f, 0.52f);
  colors[ImGuiCol_TabHovered] = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
  colors[ImGuiCol_TabActive] = ImVec4(0.20f, 0.20f, 0.20f, 0.36f);
  colors[ImGuiCol_TabUnfocused] = ImVec4(0.00f, 0.00f, 0.00f, 0.52f);
  colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
  colors[ImGuiCol_DockingPreview] = ImVec4(0.33f, 0.67f, 0.86f, 1.00f);
  colors[ImGuiCol_DockingEmptyBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
  colors[ImGuiCol_PlotLines] = ImVec4(1.00f, 0.00f, 0.00f, 1.00f);
  colors[ImGuiCol_PlotLinesHovered] = ImVec4(1.00f, 0.00f, 0.00f, 1.00f);
  colors[ImGuiCol_PlotHistogram] = ImVec4(1.00f, 0.00f, 0.00f, 1.00f);
  colors[ImGuiCol_PlotHistogramHovered] = ImVec4(1.00f, 0.00f, 0.00f, 1.00f);
  colors[ImGuiCol_TableHeaderBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.52f);
  colors[ImGuiCol_TableBorderStrong] = ImVec4(0.00f, 0.00f, 0.00f, 0.52f);
  colors[ImGuiCol_TableBorderLight] = ImVec4(0.28f, 0.28f, 0.28f, 0.29f);
  colors[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
  colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
  colors[ImGuiCol_TextSelectedBg] = ImVec4(0.20f, 0.22f, 0.23f, 1.00f);
  colors[ImGuiCol_DragDropTarget] = ImVec4(0.33f, 0.67f, 0.86f, 1.00f);
  colors[ImGuiCol_NavHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
  colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
  colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.15f, 0.15f, 0.15f, 0.20f);
  colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.15f, 0.15f, 0.15f, 0.35f);

  ImGuiStyle& style = ImGui::GetStyle();
  style.WindowPadding = ImVec2(8.00f, 8.00f);
  style.FramePadding = ImVec2(5.00f, 2.00f);
  style.CellPadding = ImVec2(6.00f, 6.00f);
  style.ItemSpacing = ImVec2(6.00f, 6.00f);
  style.ItemInnerSpacing = ImVec2(6.00f, 6.00f);
  style.TouchExtraPadding = ImVec2(0.00f, 0.00f);
  style.IndentSpacing = 25;
  style.ScrollbarSize = 15;
  style.GrabMinSize = 10;
  style.WindowBorderSize = 1;
  style.ChildBorderSize = 1;
  style.PopupBorderSize = 1;
  style.FrameBorderSize = 1;
  style.TabBorderSize = 1;
  style.WindowRounding = 7;
  style.ChildRounding = 4;
  style.FrameRounding = 3;
  style.PopupRounding = 4;
  style.ScrollbarRounding = 9;
  style.GrabRounding = 3;
  style.LogSliderDeadzone = 4;
  style.TabRounding = 4;
}

static void ApplyCommonStyle(Style selectedStyle) {
  ImGuiStyle& style = ImGui::GetStyle();
  ImVec4* colors = style.Colors;

  struct Palette {
    ImVec4 text;
    ImVec4 textDisabled;
    ImVec4 canvas;
    ImVec4 window;
    ImVec4 surface;
    ImVec4 control;
    ImVec4 border;
    ImVec4 accent;
    ImVec4 accentStrong;
  } palette;

  switch (selectedStyle) {
    case Style::CLASSIC:
      palette = {ImVec4(0.96f, 0.97f, 0.98f, 1.00f),
                 ImVec4(0.66f, 0.69f, 0.73f, 1.00f),
                 ImVec4(0.075f, 0.085f, 0.10f, 1.00f),
                 ImVec4(0.16f, 0.17f, 0.19f, 1.00f),
                 ImVec4(0.21f, 0.23f, 0.26f, 1.00f),
                 ImVec4(0.27f, 0.29f, 0.33f, 1.00f),
                 ImVec4(0.48f, 0.52f, 0.58f, 0.72f),
                 ImVec4(0.20f, 0.68f, 0.82f, 1.00f),
                 ImVec4(0.12f, 0.78f, 0.94f, 1.00f)};
      break;
    case Style::DARK:
      palette = {ImVec4(0.93f, 0.96f, 1.00f, 1.00f),
                 ImVec4(0.60f, 0.68f, 0.78f, 1.00f),
                 ImVec4(0.012f, 0.025f, 0.055f, 1.00f),
                 ImVec4(0.045f, 0.075f, 0.125f, 1.00f),
                 ImVec4(0.065f, 0.105f, 0.17f, 1.00f),
                 ImVec4(0.095f, 0.15f, 0.235f, 1.00f),
                 ImVec4(0.29f, 0.39f, 0.54f, 0.68f),
                 ImVec4(0.31f, 0.64f, 0.98f, 1.00f),
                 ImVec4(0.52f, 0.78f, 1.00f, 1.00f)};
      break;
    case Style::LIGHT:
      palette = {ImVec4(0.12f, 0.12f, 0.12f, 1.00f),
                 ImVec4(0.42f, 0.42f, 0.42f, 1.00f),
                 ImVec4(0.92f, 0.92f, 0.92f, 1.00f),
                 ImVec4(1.00f, 1.00f, 1.00f, 1.00f),
                 ImVec4(0.98f, 0.98f, 0.98f, 1.00f),
                 ImVec4(0.90f, 0.90f, 0.90f, 1.00f),
                 ImVec4(0.62f, 0.62f, 0.62f, 1.00f),
                 ImVec4(0.20f, 0.47f, 0.82f, 1.00f),
                 ImVec4(0.10f, 0.35f, 0.70f, 1.00f)};
      break;
    case Style::DEEP_DARK:
      palette = {ImVec4(0.96f, 0.97f, 0.99f, 1.00f),
                 ImVec4(0.62f, 0.65f, 0.70f, 1.00f),
                 ImVec4(0.005f, 0.007f, 0.012f, 1.00f),
                 ImVec4(0.025f, 0.028f, 0.035f, 1.00f),
                 ImVec4(0.055f, 0.06f, 0.075f, 1.00f),
                 ImVec4(0.09f, 0.10f, 0.125f, 1.00f),
                 ImVec4(0.34f, 0.37f, 0.43f, 0.68f),
                 ImVec4(0.35f, 0.72f, 0.90f, 1.00f),
                 ImVec4(0.55f, 0.86f, 1.00f, 1.00f)};
      break;
  }

  auto withAlpha = [](ImVec4 color, float alpha) {
    color.w = alpha;
    return color;
  };
  colors[ImGuiCol_Text] = palette.text;
  colors[ImGuiCol_TextDisabled] = palette.textDisabled;
  colors[ImGuiCol_WindowBg] = palette.window;
  colors[ImGuiCol_ChildBg] = palette.surface;
  colors[ImGuiCol_PopupBg] = palette.surface;
  colors[ImGuiCol_Border] = palette.border;
  colors[ImGuiCol_BorderShadow] = withAlpha(palette.canvas, 0.35f);
  colors[ImGuiCol_FrameBg] = palette.control;
  colors[ImGuiCol_FrameBgHovered] = withAlpha(palette.accent, 0.35f);
  colors[ImGuiCol_FrameBgActive] = withAlpha(palette.accent, 0.55f);
  colors[ImGuiCol_TitleBg] = palette.window;
  colors[ImGuiCol_TitleBgActive] = palette.surface;
  colors[ImGuiCol_MenuBarBg] = palette.surface;
  colors[ImGuiCol_ScrollbarBg] = palette.canvas;
  colors[ImGuiCol_ScrollbarGrab] = withAlpha(palette.border, 0.80f);
  colors[ImGuiCol_ScrollbarGrabHovered] = palette.accent;
  colors[ImGuiCol_ScrollbarGrabActive] = palette.accentStrong;
  colors[ImGuiCol_CheckMark] = palette.accentStrong;
  colors[ImGuiCol_SliderGrab] = palette.accent;
  colors[ImGuiCol_SliderGrabActive] = palette.accentStrong;
  colors[ImGuiCol_Button] = palette.control;
  colors[ImGuiCol_ButtonHovered] = withAlpha(palette.accent, 0.55f);
  colors[ImGuiCol_ButtonActive] = withAlpha(palette.accentStrong, 0.78f);
  colors[ImGuiCol_Header] = withAlpha(palette.control, 0.92f);
  colors[ImGuiCol_HeaderHovered] = withAlpha(palette.accent, 0.48f);
  colors[ImGuiCol_HeaderActive] = withAlpha(palette.accent, 0.68f);
  colors[ImGuiCol_Separator] = palette.border;
  colors[ImGuiCol_SeparatorHovered] = palette.accent;
  colors[ImGuiCol_SeparatorActive] = palette.accentStrong;
  colors[ImGuiCol_ResizeGrip] = withAlpha(palette.border, 0.65f);
  colors[ImGuiCol_ResizeGripHovered] = palette.accent;
  colors[ImGuiCol_ResizeGripActive] = palette.accentStrong;
  colors[ImGuiCol_InputTextCursor] = palette.accentStrong;
  colors[ImGuiCol_Tab] = palette.control;
  colors[ImGuiCol_TabHovered] = withAlpha(palette.accent, 0.62f);
  colors[ImGuiCol_TabActive] = withAlpha(palette.accent, 0.42f);
  colors[ImGuiCol_TabUnfocused] = palette.window;
  colors[ImGuiCol_TabUnfocusedActive] = palette.surface;
  colors[ImGuiCol_DockingPreview] = withAlpha(palette.accent, 0.70f);
  colors[ImGuiCol_DockingEmptyBg] = palette.canvas;
  colors[ImGuiCol_PlotLines] = palette.accent;
  colors[ImGuiCol_PlotLinesHovered] = palette.accentStrong;
  colors[ImGuiCol_PlotHistogram] = palette.accent;
  colors[ImGuiCol_PlotHistogramHovered] = palette.accentStrong;
  colors[ImGuiCol_TableHeaderBg] = palette.control;
  colors[ImGuiCol_TableBorderStrong] = palette.border;
  colors[ImGuiCol_TableBorderLight] = withAlpha(palette.border, 0.45f);
  colors[ImGuiCol_TextLink] = palette.accentStrong;
  colors[ImGuiCol_TextSelectedBg] = withAlpha(palette.accent, 0.42f);
  colors[ImGuiCol_DragDropTarget] = palette.accentStrong;
  colors[ImGuiCol_NavHighlight] = palette.accentStrong;
  colors[ImGuiCol_NavWindowingHighlight] = palette.accentStrong;
  colors[ImGuiCol_NavWindowingDimBg] = withAlpha(palette.canvas, 0.55f);
  colors[ImGuiCol_ModalWindowDimBg] = withAlpha(palette.canvas, 0.55f);
  style.WindowPadding = ImVec2(8.0f, 7.0f);
  style.FramePadding = ImVec2(6.0f, 4.0f);
  style.CellPadding = ImVec2(6.0f, 4.0f);
  style.ItemSpacing = ImVec2(6.0f, 5.0f);
  style.ItemInnerSpacing = ImVec2(5.0f, 4.0f);
  style.TouchExtraPadding = ImVec2(1.0f, 1.0f);
  style.IndentSpacing = 16.0f;
  style.ScrollbarSize = 14.0f;
  style.GrabMinSize = 13.0f;
  style.WindowBorderSize = 1.0f;
  style.ChildBorderSize = 1.0f;
  style.PopupBorderSize = 1.0f;
  style.FrameBorderSize = 1.0f;
  style.TabBorderSize = 0.0f;
  style.WindowRounding = 4.0f;
  style.ChildRounding = 3.0f;
  style.FrameRounding = 2.0f;
  style.PopupRounding = 4.0f;
  style.ScrollbarRounding = 5.0f;
  style.GrabRounding = 2.0f;
  style.TabRounding = 3.0f;
  style.LogSliderDeadzone = 4.0f;
  style.WindowBorderHoverPadding = 4.0f;
  style.ScrollbarPadding = 2.0f;
  style.ImageRounding = 4.0f;
  style.ImageBorderSize = 0.0f;
  style.TabMinWidthBase = 64.0f;
  style.TabMinWidthShrink = 48.0f;
  style.TabBarBorderSize = 1.0f;
  style.TabBarOverlineSize = 0.0f;
  style.TreeLinesFlags = ImGuiTreeNodeFlags_DrawLinesNone;
  style.DragDropTargetRounding = 4.0f;
  style.DragDropTargetBorderSize = 2.0f;
  style.DragDropTargetPadding = 2.0f;
  style.SeparatorSize = 1.0f;
  style.SeparatorTextBorderSize = 0.0f;
  style.SeparatorTextAlign = ImVec2(0.0f, 0.5f);
  style.SeparatorTextPadding = ImVec2(0.0f, 8.0f);
  style.DockingSeparatorSize = 4.0f;
  style.HoverStationaryDelay = 0.15f;
  style.HoverDelayShort = 0.35f;
  style.HoverDelayNormal = 0.60f;
  style.HoverFlagsForTooltipMouse = ImGuiHoveredFlags_Stationary |
                                    ImGuiHoveredFlags_DelayShort |
                                    ImGuiHoveredFlags_AllowWhenDisabled;
  style.HoverFlagsForTooltipNav = ImGuiHoveredFlags_NoSharedDelay |
                                  ImGuiHoveredFlags_DelayNormal |
                                  ImGuiHoveredFlags_AllowWhenDisabled;

  ImPlotStyle& plotStyle = ImPlot::GetStyle();
  plotStyle.Colors[ImPlotCol_FrameBg] = palette.control;
  plotStyle.Colors[ImPlotCol_PlotBg] = palette.window;
  plotStyle.Colors[ImPlotCol_PlotBorder] = palette.border;
  plotStyle.Colors[ImPlotCol_LegendBg] = palette.surface;
  plotStyle.Colors[ImPlotCol_LegendBorder] = palette.border;
  plotStyle.Colors[ImPlotCol_LegendText] = palette.text;
  plotStyle.Colors[ImPlotCol_TitleText] = palette.text;
  plotStyle.Colors[ImPlotCol_InlayText] = palette.text;
  plotStyle.Colors[ImPlotCol_AxisText] = palette.textDisabled;
  plotStyle.Colors[ImPlotCol_AxisGrid] = withAlpha(palette.border, 0.60f);
  plotStyle.Colors[ImPlotCol_AxisTick] = palette.border;
  plotStyle.Colors[ImPlotCol_AxisBgHovered] = withAlpha(palette.accent, 0.35f);
  plotStyle.Colors[ImPlotCol_AxisBgActive] = withAlpha(palette.accent, 0.55f);
  plotStyle.Colors[ImPlotCol_Selection] = withAlpha(palette.accent, 0.45f);
  plotStyle.Colors[ImPlotCol_Crosshairs] = palette.accentStrong;
  plotStyle.PlotDefaultSize = ImVec2(400.0f, 300.0f);
  plotStyle.PlotMinSize = ImVec2(200.0f, 150.0f);
  plotStyle.PlotBorderSize = 1.0f;
  plotStyle.MinorAlpha = 0.18f;
  plotStyle.MajorTickLen = ImVec2(6.0f, 6.0f);
  plotStyle.MinorTickLen = ImVec2(3.0f, 3.0f);
  plotStyle.MajorTickSize = ImVec2(1.0f, 1.0f);
  plotStyle.MinorTickSize = ImVec2(1.0f, 1.0f);
  plotStyle.MajorGridSize = ImVec2(1.0f, 1.0f);
  plotStyle.MinorGridSize = ImVec2(1.0f, 1.0f);
  plotStyle.DigitalPadding = 20.0f;
  plotStyle.DigitalSpacing = 4.0f;
  plotStyle.PlotPadding = ImVec2(12.0f, 12.0f);
  plotStyle.LabelPadding = ImVec2(8.0f, 6.0f);
  plotStyle.LegendPadding = ImVec2(10.0f, 10.0f);
  plotStyle.LegendInnerPadding = ImVec2(8.0f, 6.0f);
  plotStyle.LegendSpacing = ImVec2(8.0f, 4.0f);
  plotStyle.MousePosPadding = ImVec2(10.0f, 8.0f);
  plotStyle.AnnotationPadding = ImVec2(6.0f, 4.0f);
  plotStyle.Colormap = ImPlotColormap_Paired;

  gContext->clearColor = palette.canvas;
}

static void ScaleStyle(float scale) {
  ImGuiStyle& style = ImGui::GetStyle();
  const ImGuiStyle& unscaled = *gContext->unscaledStyle;
  style.ScaleAllSizes(scale);

  // ScaleAllSizes truncates, so a metric of 1 rounds away to nothing below
  // 100%. Keep the ones that were non-zero non-zero.
  auto keepHairline = [](float scaled, float base) {
    return (base > 0.0f && scaled < 1.0f) ? 1.0f : scaled;
  };
  style.WindowBorderSize =
      keepHairline(style.WindowBorderSize, unscaled.WindowBorderSize);
  style.ChildBorderSize =
      keepHairline(style.ChildBorderSize, unscaled.ChildBorderSize);
  style.PopupBorderSize =
      keepHairline(style.PopupBorderSize, unscaled.PopupBorderSize);
  style.FrameBorderSize =
      keepHairline(style.FrameBorderSize, unscaled.FrameBorderSize);
  style.TabBorderSize =
      keepHairline(style.TabBorderSize, unscaled.TabBorderSize);
  style.TabBarBorderSize =
      keepHairline(style.TabBarBorderSize, unscaled.TabBarBorderSize);
  style.SeparatorSize =
      keepHairline(style.SeparatorSize, unscaled.SeparatorSize);
  style.TreeLinesSize =
      keepHairline(style.TreeLinesSize, unscaled.TreeLinesSize);
  // Zero would draw no software cursor, and ImGui also multiplies the
  // tooltip offset by it.
  style.MouseCursorScale =
      keepHairline(style.MouseCursorScale, unscaled.MouseCursorScale);

  // ImPlot has no ScaleAllSizes of its own, and ApplyCommonStyle rewrites
  // every one of these from constants on the call above, so the values read
  // here are unscaled and scaling them cannot compound.
  ImPlotStyle& plotStyle = ImPlot::GetStyle();
  const ImPlotStyle plotBase = plotStyle;
  auto keepHairlineVec = [&keepHairline](ImVec2 scaled, ImVec2 base) {
    return ImVec2{keepHairline(scaled.x, base.x),
                  keepHairline(scaled.y, base.y)};
  };
  plotStyle.PlotBorderSize = keepHairline(
      ImTrunc(plotStyle.PlotBorderSize * scale), plotBase.PlotBorderSize);
  plotStyle.MajorTickSize = keepHairlineVec(
      ImTrunc(plotStyle.MajorTickSize * scale), plotBase.MajorTickSize);
  plotStyle.MinorTickSize = keepHairlineVec(
      ImTrunc(plotStyle.MinorTickSize * scale), plotBase.MinorTickSize);
  plotStyle.MajorGridSize = keepHairlineVec(
      ImTrunc(plotStyle.MajorGridSize * scale), plotBase.MajorGridSize);
  plotStyle.MinorGridSize = keepHairlineVec(
      ImTrunc(plotStyle.MinorGridSize * scale), plotBase.MinorGridSize);
  plotStyle.PlotDefaultSize = ImTrunc(plotStyle.PlotDefaultSize * scale);
  plotStyle.PlotMinSize = ImTrunc(plotStyle.PlotMinSize * scale);
  plotStyle.DigitalPadding = ImTrunc(plotStyle.DigitalPadding * scale);
  plotStyle.DigitalSpacing = ImTrunc(plotStyle.DigitalSpacing * scale);
  plotStyle.MajorTickLen = ImTrunc(plotStyle.MajorTickLen * scale);
  plotStyle.MinorTickLen = ImTrunc(plotStyle.MinorTickLen * scale);
  plotStyle.PlotPadding = ImTrunc(plotStyle.PlotPadding * scale);
  plotStyle.LabelPadding = ImTrunc(plotStyle.LabelPadding * scale);
  plotStyle.LegendPadding = ImTrunc(plotStyle.LegendPadding * scale);
  plotStyle.LegendInnerPadding = ImTrunc(plotStyle.LegendInnerPadding * scale);
  plotStyle.LegendSpacing = ImTrunc(plotStyle.LegendSpacing * scale);
  plotStyle.MousePosPadding = ImTrunc(plotStyle.MousePosPadding * scale);
  plotStyle.AnnotationPadding = ImTrunc(plotStyle.AnnotationPadding * scale);
}

void SetStyle(Style style) {
  gContext->style = static_cast<int>(style);
  if (!ImGui::GetCurrentContext()) {
    return;
  }
  // From the unscaled baseline each time: ScaleAllSizes multiplies in place,
  // and ApplyCommonStyle rewrites only some of what it scales, so the rest
  // would compound across zoom changes. The font fields belong to
  // UpdateFontScale, which runs before this.
  ImGuiStyle& current = ImGui::GetStyle();
  const float fontSizeBase = current.FontSizeBase;
  const float fontScaleMain = current.FontScaleMain;
  const float fontScaleDpi = current.FontScaleDpi;
  if (gContext->unscaledStyle) {
    current = *gContext->unscaledStyle;
  }
  current.FontSizeBase = fontSizeBase;
  current.FontScaleMain = fontScaleMain;
  current.FontScaleDpi = fontScaleDpi;

  switch (style) {
    case Style::CLASSIC:
      ImGui::StyleColorsClassic();
      break;
    case Style::DARK:
      ImGui::StyleColorsDark();
      break;
    case Style::LIGHT:
      ImGui::StyleColorsLight();
      break;
    case Style::DEEP_DARK:
      StyleColorsDeepDark();
      break;
    default:
      style = Style::CLASSIC;
      ImGui::StyleColorsClassic();
      break;
  }
  ApplyCommonStyle(style);

  // Captured before scaling, so the next call rebuilds from it. Anything the
  // application set on the style rides along rather than being reset.
  gContext->unscaledStyle = current;
  ScaleStyle(gContext->styleScale);
}

void EmitViewMenu() {
  if (ImGui::BeginMenu("View")) {
    if (ImGui::BeginMenu("Style")) {
      bool selected;
      selected = gContext->style == static_cast<int>(Style::CLASSIC);
      if (ImGui::MenuItem("Classic", nullptr, &selected, true)) {
        SetStyle(Style::CLASSIC);
      }
      selected = gContext->style == static_cast<int>(Style::DARK);
      if (ImGui::MenuItem("Dark", nullptr, &selected, true)) {
        SetStyle(Style::DARK);
      }
      selected = gContext->style == static_cast<int>(Style::LIGHT);
      if (ImGui::MenuItem("Light", nullptr, &selected, true)) {
        SetStyle(Style::LIGHT);
      }
      selected = gContext->style == static_cast<int>(Style::DEEP_DARK);
      if (ImGui::MenuItem("Deep Dark", nullptr, &selected, true)) {
        SetStyle(Style::DEEP_DARK);
      }
      ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Font")) {
      for (auto&& makeFont : gContext->makeFonts) {
        auto& name = makeFont.GetName();
        bool selected = gContext->defaultFontName == name;
        if (ImGui::MenuItem(name.c_str(), nullptr, &selected)) {
          SetDefaultFontByName(name);
        }
      }
      ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Zoom")) {
      for (int i = 50; i <= 200; i += 25) {
        char label[20];
        std::snprintf(label, sizeof(label), "%d%%", i);
        bool selected = gContext->userScale == i;
        if (ImGui::MenuItem(label, nullptr, &selected)) {
          gContext->userScale = i;
        }
      }
      ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Frame Rate")) {
      bool selected;
      selected = gContext->fps == 0;
      if (ImGui::MenuItem("vsync", nullptr, &selected)) {
        SetFPS(0);
      }
      selected = gContext->fps == 30;
      if (ImGui::MenuItem("30 fps", nullptr, &selected)) {
        SetFPS(30);
      }
      selected = gContext->fps == 60;
      if (ImGui::MenuItem("60 fps", nullptr, &selected)) {
        SetFPS(60);
      }
      selected = gContext->fps == 120;
      if (ImGui::MenuItem("120 fps", nullptr, &selected)) {
        SetFPS(120);
      }
      ImGui::EndMenu();
    }

    if (!gContext->saveSettings) {
      ImGui::MenuItem("Reset UI on Exit?", nullptr, &gContext->resetOnExit);
    }
    ImGui::EndMenu();
  }
}

void MaxFit(ImVec2* min, ImVec2* max, float width, float height) {
  float destWidth = max->x - min->x;
  float destHeight = max->y - min->y;
  if (width == 0 || height == 0) {
    return;
  }
  if (destWidth * height > destHeight * width) {
    float outputWidth = width * destHeight / height;
    min->x += (destWidth - outputWidth) / 2;
    max->x -= (destWidth - outputWidth) / 2;
  } else {
    float outputHeight = height * destWidth / width;
    min->y += (destHeight - outputHeight) / 2;
    max->y -= (destHeight - outputHeight) / 2;
  }
}

}  // namespace wpi::gui
