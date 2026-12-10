// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <cstdlib>
#include <functional>
#include <string>
#include <utility>

#include "wpi/gui/wpigui.hpp"
#include "wpi/gui/wpigui_internal.hpp"

// Keep context operations in their own archive member so GUI extensions can
// use the host's context without linking the SDL renderer.
namespace wpi::gui {

Context* gContext;

Context* GetCurrentContext() {
  return gContext;
}

void SetCurrentContext(Context* context) {
  gContext = context;
}

void Exit() {
  if (!gContext) {
    return;
  }
  gContext->exit = true;
}

void AddInit(std::function<void()> initialize) {
  if (initialize) {
    gContext->initializers.emplace_back(std::move(initialize));
  }
}

void AddWindowScaler(std::function<void(float scale)> windowScaler) {
  if (windowScaler) {
    gContext->windowScalers.emplace_back(std::move(windowScaler));
  }
}

void AddExit(std::function<void()> shutdown) {
  if (shutdown) {
    gContext->exitHandlers.emplace_back(std::move(shutdown));
  }
}

void AddEarlyExecute(std::function<void()> execute) {
  if (execute) {
    gContext->earlyExecutors.emplace_back(std::move(execute));
  }
}

void AddLateExecute(std::function<void()> execute) {
  if (execute) {
    gContext->lateExecutors.emplace_back(std::move(execute));
  }
}

void AddPreSwap(std::function<void()> execute) {
  if (execute) {
    gContext->preSwapExecutors.emplace_back(std::move(execute));
  }
}

void AddPostSwap(std::function<void()> execute) {
  if (execute) {
    gContext->postSwapExecutors.emplace_back(std::move(execute));
  }
}

void AddEventHandler(std::function<void(SDL_Event& event)> handler) {
  if (handler) {
    gContext->eventHandlers.emplace_back(std::move(handler));
  }
}

void ConfigureCustomSaveSettings(std::function<void()> load,
                                 std::function<void()> loadIni,
                                 std::function<void(bool)> save) {
  gContext->loadSettings = load;
  gContext->loadIniSettings = loadIni;
  gContext->saveSettings = save;
}

SDL_Window* GetSystemWindow() {
  return gContext->window;
}

void SetFPS(int fps) {
  gContext->fps = fps;
}

void AddDefaultFont(
    const char* name,
    std::function<ImFont*(ImGuiIO& io, float size, const ImFontConfig* cfg)>
        makeFont) {
  if (makeFont) {
    gContext->makeFonts.emplace_back(name, std::move(makeFont));
  }
}

std::string GetPlatformSaveFileDir() {
#if defined(_MSC_VER)
  const char* env = std::getenv("APPDATA");
  if (env) {
    return env + std::string("/");
  }
#elif defined(__APPLE__)
  const char* env = std::getenv("HOME");
  if (env) {
    return env + std::string("/Library/Preferences/");
  }
#else
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  const char* env = std::getenv("HOME");
  if (xdg) {
    return xdg + std::string("/");
  } else if (env) {
    return env + std::string("/.config/");
  }
#endif
  return "";
}

void ConfigurePlatformSaveFile(const std::string& name) {
  gContext->iniPath = GetPlatformSaveFileDir() + name;
}

}  // namespace wpi::gui
