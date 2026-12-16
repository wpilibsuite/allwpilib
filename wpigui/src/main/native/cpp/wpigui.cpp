// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/gui/wpigui.hpp"

#include <stdint.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <implot.h>
#include <stb_image.h>

#include "wpi/gui/wpigui_internal.hpp"

using namespace wpi::gui;

#ifdef __APPLE__
namespace wpi::gui {
void ConfigureMetalSwapchain(SDL_Window* window);
}  // namespace wpi::gui
#endif

namespace wpi {

namespace {
enum class RendererBackend { NONE, GPU, SDL_RENDERER };

struct RendererContext {
  SDL_GPUTransferBuffer* textureTransferBuffer = nullptr;
  uint32_t textureTransferBufferSize = 0;
  SDL_Renderer* sdlRenderer = nullptr;
  RendererBackend backend = RendererBackend::NONE;
  SDL_GPUPresentMode presentMode = SDL_GPU_PRESENTMODE_VSYNC;
  bool vsync = false;
  bool gpuWindowClaimed = false;
  bool imguiRendererInitialized = false;
};

RendererContext gRendererContext;

struct GPUFrame {
  SDL_GPUCommandBuffer* commandBuffer = nullptr;
  SDL_GPUTexture* swapchainTexture = nullptr;
  uint32_t swapchainWidth = 0;
  uint32_t swapchainHeight = 0;
};

constexpr const char* WPIGUI_FORCE_RENDERER_ENV = "WPIGUI_FORCE_RENDERER";
constexpr const char* WPIGUI_SDL_GPU_DEBUG_ENV = "WPIGUI_SDL_GPU_DEBUG";

enum class RendererOverride { NONE, FORCE_2D, FORCE_3D };

static bool EqualsIgnoreCase(const char* lhs, const char* rhs) {
  while (*lhs != '\0' && *rhs != '\0') {
    if (std::tolower(static_cast<unsigned char>(*lhs)) !=
        std::tolower(static_cast<unsigned char>(*rhs))) {
      return false;
    }
    ++lhs;
    ++rhs;
  }
  return *lhs == '\0' && *rhs == '\0';
}

#if defined(__linux__)
static bool ContainsIgnoreCase(const std::string& value, const char* match) {
  const char* matchEnd = match + std::strlen(match);
  return std::search(value.begin(), value.end(), match, matchEnd,
                     [](char lhs, char rhs) {
                       return std::tolower(static_cast<unsigned char>(lhs)) ==
                              std::tolower(static_cast<unsigned char>(rhs));
                     }) != value.end();
}
#endif

static bool IsEnvironmentFlagEnabled(const char* name) {
  const char* value = std::getenv(name);
  if (!value || *value == '\0') {
    return false;
  }

  return !EqualsIgnoreCase(value, "0") && !EqualsIgnoreCase(value, "false") &&
         !EqualsIgnoreCase(value, "off") && !EqualsIgnoreCase(value, "no");
}

static RendererOverride GetRendererOverride() {
  const char* value = std::getenv(WPIGUI_FORCE_RENDERER_ENV);
  if (!value || *value == '\0' || EqualsIgnoreCase(value, "0") ||
      EqualsIgnoreCase(value, "false") || EqualsIgnoreCase(value, "off") ||
      EqualsIgnoreCase(value, "no")) {
    return RendererOverride::NONE;
  }

  if (EqualsIgnoreCase(value, "2d") || EqualsIgnoreCase(value, "sdl") ||
      EqualsIgnoreCase(value, "renderer") ||
      EqualsIgnoreCase(value, "sdlrenderer")) {
    return RendererOverride::FORCE_2D;
  }

  if (EqualsIgnoreCase(value, "3d") || EqualsIgnoreCase(value, "gpu") ||
      EqualsIgnoreCase(value, "sdlgpu")) {
    return RendererOverride::FORCE_3D;
  }

  std::fprintf(stderr,
               "%s has unsupported value \"%s\"; expected 2d or 3d. Ignoring "
               "renderer override.\n",
               WPIGUI_FORCE_RENDERER_ENV, value);
  return RendererOverride::NONE;
}

static bool IsSdlGpuDebugEnabled() {
  return IsEnvironmentFlagEnabled(WPIGUI_SDL_GPU_DEBUG_ENV);
}

static bool ApplyRendererOverride(RendererPreference* rendererPreference) {
  switch (GetRendererOverride()) {
    case RendererOverride::FORCE_2D:
      if (*rendererPreference == RendererPreference::REQUIRE_3D) {
        std::fprintf(stderr,
                     "%s=2d is set, but this wpigui application requires SDL "
                     "GPU.\n",
                     WPIGUI_FORCE_RENDERER_ENV);
        return false;
      }
      std::fprintf(stderr, "%s=2d is set; using SDL 2D renderer for wpigui.\n",
                   WPIGUI_FORCE_RENDERER_ENV);
      *rendererPreference = RendererPreference::PREFER_2D;
      return true;
    case RendererOverride::FORCE_3D:
      std::fprintf(stderr, "%s=3d is set; using SDL GPU renderer for wpigui.\n",
                   WPIGUI_FORCE_RENDERER_ENV);
      *rendererPreference = RendererPreference::REQUIRE_3D;
      return true;
    case RendererOverride::NONE:
      return true;
  }

  return true;
}

static bool ShouldUse2DRenderer(RendererPreference rendererPreference) {
  return rendererPreference == RendererPreference::PREFER_2D;
}

static void Set2DRendererVSync(bool vsync) {
  SDL_SetRenderVSync(gRendererContext.sdlRenderer, vsync ? 1 : 0);
  gRendererContext.vsync = vsync;
}

static double GetFrameRateLimit() {
  if (gContext->fps != 0 || gRendererContext.backend != RendererBackend::GPU ||
      gRendererContext.presentMode != SDL_GPU_PRESENTMODE_MAILBOX) {
    return gContext->fps;
  }

  // Mailbox can render faster than the display refreshes. Query each frame to
  // follow changes to the window's display and its refresh rate.
  SDL_DisplayID display = SDL_GetDisplayForWindow(gContext->window);
  const SDL_DisplayMode* mode =
      display ? SDL_GetCurrentDisplayMode(display) : nullptr;
  if (mode && mode->refresh_rate > 0.0f && std::isfinite(mode->refresh_rate)) {
    // Leave some headroom for timer jitter when pacing independently of vblank.
    return mode->refresh_rate * 1.05;
  }

  return 60.0 * 1.05;  // fallback
}

static SDL_GPUTextureFormat SDLGPUTextureFormat(PixelFormat format) {
  switch (format) {
    case PixelFormat::RGBA:
      return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    case PixelFormat::BGRA:
      return SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    default:
      return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  }
}

static SDL_PixelFormat SDLRendererTextureFormat(PixelFormat format) {
  switch (format) {
    case PixelFormat::RGBA:
      return SDL_PIXELFORMAT_RGBA32;
    case PixelFormat::BGRA:
      return SDL_PIXELFORMAT_BGRA32;
    default:
      return SDL_PIXELFORMAT_RGBA32;
  }
}

static bool UploadGPUTexture(SDL_GPUTexture* texture, int width, int height,
                             const unsigned char* data) {
  if (!texture || width <= 0 || height <= 0 || !data) {
    return texture != nullptr;
  }

  uint64_t uploadSize = static_cast<uint64_t>(width) * height * 4;
  if (uploadSize > (std::numeric_limits<uint32_t>::max)() - 1024) {
    return false;
  }

  if (gRendererContext.textureTransferBufferSize < uploadSize) {
    SDL_ReleaseGPUTransferBuffer(gContext->gpuDevice,
                                 gRendererContext.textureTransferBuffer);

    uint32_t transferSize = static_cast<uint32_t>(uploadSize + 1024);
    SDL_GPUTransferBufferCreateInfo transferBufferInfo = {};
    transferBufferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    transferBufferInfo.size = transferSize;
    gRendererContext.textureTransferBuffer =
        SDL_CreateGPUTransferBuffer(gContext->gpuDevice, &transferBufferInfo);
    if (!gRendererContext.textureTransferBuffer) {
      gRendererContext.textureTransferBufferSize = 0;
      return false;
    }
    gRendererContext.textureTransferBufferSize = transferSize;
  }

  void* texturePtr = SDL_MapGPUTransferBuffer(
      gContext->gpuDevice, gRendererContext.textureTransferBuffer, true);
  if (!texturePtr) {
    return false;
  }
  std::memcpy(texturePtr, data, static_cast<size_t>(uploadSize));
  SDL_UnmapGPUTransferBuffer(gContext->gpuDevice,
                             gRendererContext.textureTransferBuffer);

  SDL_GPUTextureTransferInfo transferInfo = {};
  transferInfo.offset = 0;
  transferInfo.transfer_buffer = gRendererContext.textureTransferBuffer;

  SDL_GPUTextureRegion textureRegion = {};
  textureRegion.texture = texture;
  textureRegion.w = static_cast<uint32_t>(width);
  textureRegion.h = static_cast<uint32_t>(height);
  textureRegion.d = 1;

  SDL_GPUCommandBuffer* commandBuffer =
      SDL_AcquireGPUCommandBuffer(gContext->gpuDevice);
  if (!commandBuffer) {
    return false;
  }
  SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(commandBuffer);
  SDL_UploadToGPUTexture(copyPass, &transferInfo, &textureRegion, false);
  SDL_EndGPUCopyPass(copyPass);
  return SDL_SubmitGPUCommandBuffer(commandBuffer);
}

static bool UploadRendererTexture(SDL_Texture* texture, int width, int height,
                                  const unsigned char* data) {
  if (!texture || width <= 0 || height <= 0 || !data) {
    return texture != nullptr;
  }

  return SDL_UpdateTexture(texture, nullptr, data, width * 4);
}

static bool Get2DRendererFramebufferSize(int* width, int* height) {
  if (gContext->window &&
      SDL_GetWindowSizeInPixels(gContext->window, width, height)) {
    return true;
  }

  return SDL_GetRenderOutputSize(gRendererContext.sdlRenderer, width, height);
}

static void UpdateFramebufferScale(ImDrawData* drawData,
                                   uint32_t swapchainWidth,
                                   uint32_t swapchainHeight) {
  if (drawData->DisplaySize.x <= 0.0f || drawData->DisplaySize.y <= 0.0f ||
      swapchainWidth == 0 || swapchainHeight == 0) {
    return;
  }

  drawData->FramebufferScale =
      ImVec2{swapchainWidth / drawData->DisplaySize.x,
             swapchainHeight / drawData->DisplaySize.y};
}

static bool Update2DRendererScale(ImDrawData* drawData) {
  if (drawData->DisplaySize.x <= 0.0f || drawData->DisplaySize.y <= 0.0f) {
    return false;
  }

  int framebufferWidth = 0;
  int framebufferHeight = 0;
  if (!Get2DRendererFramebufferSize(&framebufferWidth, &framebufferHeight) ||
      framebufferWidth <= 0 || framebufferHeight <= 0) {
    return false;
  }

  UpdateFramebufferScale(drawData, static_cast<uint32_t>(framebufferWidth),
                         static_cast<uint32_t>(framebufferHeight));
  return SDL_SetRenderScale(gRendererContext.sdlRenderer,
                            drawData->FramebufferScale.x,
                            drawData->FramebufferScale.y);
}

static bool CreateSDLWindow(SDL_WindowFlags windowFlags) {
  gContext->window = SDL_CreateWindow(gContext->title.c_str(), gContext->width,
                                      gContext->height, windowFlags);
  if (!gContext->window) {
    std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
    return false;
  }
  return true;
}

static void DestroySDLWindow() {
  if (gContext && gContext->window) {
    SDL_DestroyWindow(gContext->window);
    gContext->window = nullptr;
  }
}

static void DestroySDL2DRenderer() {
  if (gRendererContext.sdlRenderer) {
    SDL_DestroyRenderer(gRendererContext.sdlRenderer);
    gRendererContext.sdlRenderer = nullptr;
  }
}

static bool TryCreateSDLWindowAnd2DRenderer(SDL_WindowFlags windowFlags,
                                            std::string* error) {
  bool created = SDL_CreateWindowAndRenderer(
      gContext->title.c_str(), gContext->width, gContext->height, windowFlags,
      &gContext->window, &gRendererContext.sdlRenderer);
  if (!created && error) {
    *error = SDL_GetError();
  }

  if (!created) {
    DestroySDL2DRenderer();
    DestroySDLWindow();
    return false;
  }

  if (!gRendererContext.sdlRenderer) {
    if (error) {
      *error = "SDL 2D renderer creation returned a null renderer";
    }
    DestroySDL2DRenderer();
    DestroySDLWindow();
    return false;
  }

  return true;
}

#if defined(__linux__)
static bool IsVideoDriverAvailable(const char* name) {
  int driverCount = SDL_GetNumVideoDrivers();
  for (int i = 0; i < driverCount; ++i) {
    const char* driverName = SDL_GetVideoDriver(i);
    if (driverName && EqualsIgnoreCase(driverName, name)) {
      return true;
    }
  }
  return false;
}

static bool IsWaylandFramebufferFailure(const std::string& error) {
  const char* videoDriver = SDL_GetCurrentVideoDriver();
  return videoDriver && EqualsIgnoreCase(videoDriver, "wayland") &&
         ContainsIgnoreCase(error, "window framebuffer support not available");
}

static float GetPrimaryDisplayContentScale() {
  SDL_DisplayID primary = SDL_GetPrimaryDisplay();
  if (primary == 0) {
    return 0.0f;
  }

  return SDL_GetDisplayContentScale(primary);
}

static void SetX11ScalingFactorHint(float scale) {
  if (scale <= 1.0f || SDL_GetHint(SDL_HINT_VIDEO_X11_SCALING_FACTOR)) {
    return;
  }
  if (scale > 10.0f) {
    scale = 10.0f;
  }

  char scaleString[16];
  std::snprintf(scaleString, sizeof(scaleString), "%.2f", scale);
  SDL_SetHintWithPriority(SDL_HINT_VIDEO_X11_SCALING_FACTOR, scaleString,
                          SDL_HINT_NORMAL);
}

static bool ReinitializeVideoWithX11() {
  if (!IsVideoDriverAvailable("x11")) {
    return false;
  }
  float x11Scale = GetPrimaryDisplayContentScale();

  std::fprintf(stderr,
               "SDL Wayland 2D renderer framebuffer support is not "
               "available; retrying with the x11 video driver.\n");

  SDL_QuitSubSystem(SDL_INIT_VIDEO);
  SetX11ScalingFactorHint(x11Scale);
  SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "x11", SDL_HINT_OVERRIDE);
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: %s\n",
                 SDL_GetError());
    return false;
  }

  return true;
}
#endif

static bool CreateSDLWindowAnd2DRenderer(SDL_WindowFlags windowFlags) {
  std::string error;
  if (TryCreateSDLWindowAnd2DRenderer(windowFlags, &error)) {
    return true;
  }

#if defined(__linux__)
  if (IsWaylandFramebufferFailure(error) && ReinitializeVideoWithX11() &&
      TryCreateSDLWindowAnd2DRenderer(windowFlags, &error)) {
    return true;
  }
#endif

  std::fprintf(stderr, "SDL_CreateWindowAndRenderer failed: %s\n",
               error.c_str());
  return false;
}

static void ShutdownGPURenderer() {
  if (gContext && gContext->gpuDevice) {
    SDL_WaitForGPUIdle(gContext->gpuDevice);
  }

  if (gRendererContext.imguiRendererInitialized) {
    ImGui_ImplSDLGPU3_Shutdown();
    gRendererContext.imguiRendererInitialized = false;
  }

  if (gContext && gContext->gpuDevice) {
    SDL_ReleaseGPUTransferBuffer(gContext->gpuDevice,
                                 gRendererContext.textureTransferBuffer);
  }
  gRendererContext.textureTransferBuffer = nullptr;
  gRendererContext.textureTransferBufferSize = 0;

  if (gRendererContext.gpuWindowClaimed && gContext && gContext->window &&
      gContext->gpuDevice) {
    SDL_ReleaseWindowFromGPUDevice(gContext->gpuDevice, gContext->window);
  }
  gRendererContext.gpuWindowClaimed = false;

  if (gContext && gContext->gpuDevice) {
    SDL_DestroyGPUDevice(gContext->gpuDevice);
    gContext->gpuDevice = nullptr;
  }
}

static void Shutdown2DRenderer() {
  if (gRendererContext.imguiRendererInitialized) {
    ImGui_ImplSDLRenderer3_Shutdown();
    gRendererContext.imguiRendererInitialized = false;
  }

  DestroySDL2DRenderer();
}

static bool TryInitGPURenderer() {
  gContext->gpuDevice = SDL_CreateGPUDevice(
      SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXBC |
          SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL |
          SDL_GPU_SHADERFORMAT_METALLIB,
      IsSdlGpuDebugEnabled(), nullptr);
  if (!gContext->gpuDevice) {
    std::fprintf(stderr, "SDL_CreateGPUDevice failed: %s\n", SDL_GetError());
    return false;
  }

  // Try to limit queued frames to reduce input-to-display latency.
  if (!SDL_SetGPUAllowedFramesInFlight(gContext->gpuDevice, 1)) {
    std::fprintf(stderr, "SDL_SetGPUAllowedFramesInFlight failed: %s\n",
                 SDL_GetError());
  }

  if (!SDL_ClaimWindowForGPUDevice(gContext->gpuDevice, gContext->window)) {
    std::fprintf(stderr, "SDL_ClaimWindowForGPUDevice failed: %s\n",
                 SDL_GetError());
    ShutdownGPURenderer();
    return false;
  }
  gRendererContext.gpuWindowClaimed = true;

  // Mailbox presents the newest frame without queuing older frames for display.
  // Claiming the window already creates an SDR VSync swapchain.
  SDL_GPUPresentMode presentMode = SDL_GPU_PRESENTMODE_VSYNC;
  if (SDL_WindowSupportsGPUPresentMode(gContext->gpuDevice, gContext->window,
                                       SDL_GPU_PRESENTMODE_MAILBOX)) {
    if (SDL_SetGPUSwapchainParameters(gContext->gpuDevice, gContext->window,
                                      SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                                      SDL_GPU_PRESENTMODE_MAILBOX)) {
      presentMode = SDL_GPU_PRESENTMODE_MAILBOX;
    } else if (!SDL_SetGPUSwapchainParameters(gContext->gpuDevice,
                                              gContext->window,
                                              SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                                              SDL_GPU_PRESENTMODE_VSYNC)) {
      std::fprintf(stderr, "SDL_SetGPUSwapchainParameters failed: %s\n",
                   SDL_GetError());
      ShutdownGPURenderer();
      return false;
    }
  }

#ifdef __APPLE__
  ConfigureMetalSwapchain(gContext->window);
#endif

  if (!ImGui_ImplSDL3_InitForSDLGPU(gContext->window)) {
    ShutdownGPURenderer();
    return false;
  }

  ImGui_ImplSDLGPU3_InitInfo initInfo = {};
  initInfo.Device = gContext->gpuDevice;
  initInfo.ColorTargetFormat =
      SDL_GetGPUSwapchainTextureFormat(gContext->gpuDevice, gContext->window);
  initInfo.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
  initInfo.SwapchainComposition = SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
  initInfo.PresentMode = presentMode;
  if (!ImGui_ImplSDLGPU3_Init(&initInfo)) {
    ImGui_ImplSDL3_Shutdown();
    ShutdownGPURenderer();
    return false;
  }

  gRendererContext.imguiRendererInitialized = true;
  gRendererContext.presentMode = presentMode;
  gRendererContext.backend = RendererBackend::GPU;
  return true;
}

static bool TryInit2DRenderer() {
  ImGuiIO& io = ImGui::GetIO();
  if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
    std::fprintf(stderr,
                 "SDL 2D renderer does not support ImGui "
                 "multi-viewports; disabling viewports.\n");
    io.ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;
  }

  if (!gRendererContext.sdlRenderer) {
    std::fprintf(stderr, "SDL 2D renderer was not created\n");
    return false;
  }

  Set2DRendererVSync(gContext->fps == 0);

  if (!ImGui_ImplSDL3_InitForSDLRenderer(gContext->window,
                                         gRendererContext.sdlRenderer)) {
    Shutdown2DRenderer();
    return false;
  }

  if (!ImGui_ImplSDLRenderer3_Init(gRendererContext.sdlRenderer)) {
    ImGui_ImplSDL3_Shutdown();
    Shutdown2DRenderer();
    return false;
  }

  gRendererContext.imguiRendererInitialized = true;
  gRendererContext.backend = RendererBackend::SDL_RENDERER;
  return true;
}

static void NewRendererFrame() {
  switch (gRendererContext.backend) {
    case RendererBackend::GPU:
      ImGui_ImplSDLGPU3_NewFrame();
      break;
    case RendererBackend::SDL_RENDERER:
      ImGui_ImplSDLRenderer3_NewFrame();
      break;
    default:
      break;
  }
}

static GPUFrame AcquireGPUFrame() {
  GPUFrame frame;
  frame.commandBuffer = SDL_AcquireGPUCommandBuffer(gContext->gpuDevice);
  if (!frame.commandBuffer) {
    return frame;
  }

  if (!SDL_WaitAndAcquireGPUSwapchainTexture(
          frame.commandBuffer, gContext->window, &frame.swapchainTexture,
          &frame.swapchainWidth, &frame.swapchainHeight)) {
    SDL_CancelGPUCommandBuffer(frame.commandBuffer);
    return {};
  }
  return frame;
}

static void RenderGPUFrame(ImDrawData* drawData, const GPUFrame& frame) {
  if (!frame.commandBuffer) {
    return;
  }

  // Acquired images must be submitted even if event processing minimized the
  // window. A null drawData clears and presents the image without drawing UI.
  if (frame.swapchainTexture) {
    if (drawData) {
      UpdateFramebufferScale(drawData, frame.swapchainWidth,
                             frame.swapchainHeight);
      ImGui_ImplSDLGPU3_PrepareDrawData(drawData, frame.commandBuffer);
    }

    SDL_GPUColorTargetInfo targetInfo = {};
    targetInfo.texture = frame.swapchainTexture;
    targetInfo.clear_color =
        SDL_FColor{gContext->clearColor.x, gContext->clearColor.y,
                   gContext->clearColor.z, gContext->clearColor.w};
    targetInfo.load_op = SDL_GPU_LOADOP_CLEAR;
    targetInfo.store_op = SDL_GPU_STOREOP_STORE;
    targetInfo.mip_level = 0;
    targetInfo.layer_or_depth_plane = 0;
    targetInfo.cycle = false;
    SDL_GPURenderPass* renderPass =
        SDL_BeginGPURenderPass(frame.commandBuffer, &targetInfo, 1, nullptr);

    if (drawData) {
      ImGui_ImplSDLGPU3_RenderDrawData(drawData, frame.commandBuffer,
                                       renderPass);
    }

    SDL_EndGPURenderPass(renderPass);
  }

  ImGuiIO& io = ImGui::GetIO();
  if (drawData && (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)) {
    ImGui::UpdatePlatformWindows();
    ImGui::RenderPlatformWindowsDefault();
  }

  for (auto&& execute : gContext->preSwapExecutors) {
    if (execute) {
      execute();
    }
  }
  SDL_SubmitGPUCommandBuffer(frame.commandBuffer);
  for (auto&& execute : gContext->postSwapExecutors) {
    if (execute) {
      execute();
    }
  }
}

static void Render2DFrame(ImDrawData* drawData) {
  if (!Update2DRendererScale(drawData)) {
    return;
  }

  SDL_SetRenderDrawColorFloat(gRendererContext.sdlRenderer,
                              gContext->clearColor.x, gContext->clearColor.y,
                              gContext->clearColor.z, gContext->clearColor.w);
  SDL_RenderClear(gRendererContext.sdlRenderer);
  ImGui_ImplSDLRenderer3_RenderDrawData(drawData, gRendererContext.sdlRenderer);
  for (auto&& execute : gContext->preSwapExecutors) {
    if (execute) {
      execute();
    }
  }
  // A GUI extension can change the shared FPS setting during this frame.
  bool vsync = gContext->fps == 0;
  if (vsync != gRendererContext.vsync) {
    Set2DRendererVSync(vsync);
  }
  SDL_RenderPresent(gRendererContext.sdlRenderer);
  for (auto&& execute : gContext->postSwapExecutors) {
    if (execute) {
      execute();
    }
  }
}

static bool InitRenderer(SDL_WindowFlags windowFlags,
                         RendererPreference rendererPreference) {
  if (gRendererContext.sdlRenderer) {
    return TryInit2DRenderer();
  }

  if (!TryInitGPURenderer()) {
    if (rendererPreference == RendererPreference::REQUIRE_3D) {
      std::fprintf(stderr,
                   "SDL GPU is required for this wpigui application; not "
                   "falling back to the SDL 2D renderer.\n");
      return false;
    }

    std::fprintf(stderr, "Falling back to SDL 2D renderer for wpigui.\n");
    DestroySDLWindow();
    if (!CreateSDLWindowAnd2DRenderer(windowFlags)) {
      return false;
    }
    if (!TryInit2DRenderer()) {
      return false;
    }
  }

  return true;
}

static void RenderFrame(bool skipRender, const GPUFrame& gpuFrame) {
  NewRendererFrame();
  ImGui_ImplSDL3_NewFrame();
  BuildImGuiFrame();

  ImDrawData* drawData = ImGui::GetDrawData();
  if (skipRender || drawData->DisplaySize.x <= 0.0f ||
      drawData->DisplaySize.y <= 0.0f) {
    drawData = nullptr;
  }
  switch (gRendererContext.backend) {
    case RendererBackend::GPU:
      RenderGPUFrame(drawData, gpuFrame);
      break;
    case RendererBackend::SDL_RENDERER:
      if (drawData) {
        Render2DFrame(drawData);
      }
      break;
    default:
      break;
  }
}

static void ShutdownRenderer() {
  switch (gRendererContext.backend) {
    case RendererBackend::GPU:
      ShutdownGPURenderer();
      break;
    case RendererBackend::SDL_RENDERER:
      Shutdown2DRenderer();
      break;
    default:
      break;
  }
  gRendererContext.backend = RendererBackend::NONE;
}
}  // namespace

static double GetTime() {
  static const double frequency = SDL_GetPerformanceFrequency();
  return static_cast<double>(SDL_GetPerformanceCounter()) / frequency;
}

static void UpdateWindowSize(int width, int height) {
  if (!gContext->maximized) {
    gContext->width = width;
    gContext->height = height;
  }
}

static void UpdateWindowPos(int xpos, int ypos) {
  if (!gContext->maximized) {
    gContext->xPos = xpos;
    gContext->yPos = ypos;
  }
}

static void HandleWindowEvent(const SDL_WindowEvent& event) {
  if (!gContext->window ||
      event.windowID != SDL_GetWindowID(gContext->window)) {
    return;
  }

  switch (event.type) {
    case SDL_EVENT_WINDOW_RESIZED:
      UpdateWindowSize(event.data1, event.data2);
      break;
    case SDL_EVENT_WINDOW_MAXIMIZED:
      gContext->maximized = true;
      break;
    case SDL_EVENT_WINDOW_RESTORED:
      gContext->maximized = false;
      SDL_GetWindowSize(gContext->window, &gContext->width, &gContext->height);
      SDL_GetWindowPosition(gContext->window, &gContext->xPos, &gContext->yPos);
      break;
    case SDL_EVENT_WINDOW_MOVED:
      UpdateWindowPos(event.data1, event.data2);
      break;
    default:
      break;
  }
}

void gui::DestroyContext() {
  ShutdownRenderer();
  delete gContext;
  gContext = nullptr;
}

static float GetWindowContentScale() {
  // ImGui handles framebuffer pixel density separately.
  if (gContext->window) {
    float scale =
        SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(gContext->window));
    return scale <= 0.0f ? 1.0f : scale;
  }
  return 1.0f;
}

static void ShutdownGuiSystem(bool deleteSettingsFile) {
  for (auto&& shutdown : gContext->exitHandlers) {
    if (shutdown) {
      shutdown();
    }
  }
  gContext->exitHandlers.clear();

  bool shutdownSDLPlatform = gRendererContext.backend != RendererBackend::NONE;
  ShutdownRenderer();
  if (shutdownSDLPlatform) {
    ImGui_ImplSDL3_Shutdown();
  }

  ImPlot::DestroyContext();
  ImGui::DestroyContext();

  if (deleteSettingsFile) {
    std::remove(gContext->iniPath.c_str());
  }

  DestroySDLWindow();

  SDL_Quit();
}

static void CleanupFailedInitialize() {
  ShutdownGuiSystem(false);
}

bool gui::Initialize(const char* title, int width, int height,
                     RendererPreference rendererPreference,
                     ImGuiConfigFlags configFlags) {
  gContext->title = title;
  gContext->width = width;
  gContext->height = height;
  gContext->defaultWidth = width;
  gContext->defaultHeight = height;

  if (!ApplyRendererOverride(&rendererPreference)) {
    return false;
  }
  bool use2DRenderer = ShouldUse2DRenderer(rendererPreference);

  // Setup SDL
  SDL_SetMainReady();
#ifdef SDL_HINT_IME_SHOW_UI
  SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");
#elif defined(SDL_HINT_IME_IMPLEMENTED_UI)
  SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition,candidates");
#endif
  SDL_SetHint("SDL_HIDAPI_LIBUSB", "1");
  SDL_SetHint("SDL_HIDAPI_LIBUSB_GAMECUBE", "1");
  SDL_SetHint("SDL_HIDAPI_LIBUSB_WHITELIST", "1");
  SDL_SetHint("SDL_JOYSTICK_HIDAPI", "1");
  SDL_SetHint("SDL_JOYSTICK_ENHANCED_REPORTS", "auto");
  SDL_SetHint("SDL_JOYSTICK_HIDAPI_STEAM", "1");
  SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
  SDL_SetHint("SDL_JOYSTICK_LINUX_DEADZONES", "1");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD)) {
    std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    return false;
  }

  InitializeImGui(configFlags);

  // Set initial window settings
  if (gContext->width == 0 || gContext->height == 0) {
    gContext->width = gContext->defaultWidth;
    gContext->height = gContext->defaultHeight;
    gContext->loadedWidthHeight = false;
  }

  float windowScale = 1.0;
  bool maximizeWindow = gContext->maximized;
  if (!gContext->loadedWidthHeight) {
    // get the primary monitor work area to see if we have a reasonable initial
    // window size; if not, maximize, and default scaling to smaller
    SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    if (primary != 0) {
      SDL_Rect bounds;
      if (SDL_GetDisplayUsableBounds(primary, &bounds)) {
        if (bounds.w < gContext->width || bounds.h < gContext->height) {
          maximizeWindow = true;
          windowScale = (std::min)(bounds.w * 1.0 / gContext->width,
                                   bounds.h * 1.0 / gContext->height);
        }
      }
    }
  }

  SDL_WindowFlags windowFlags =
      SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
  if (gContext->xPos != -1 && gContext->yPos != -1) {
    windowFlags |= SDL_WINDOW_HIDDEN;
  }
  if (maximizeWindow) {
    windowFlags |= SDL_WINDOW_MAXIMIZED;
  }

  if (use2DRenderer) {
    if (!CreateSDLWindowAnd2DRenderer(windowFlags)) {
      CleanupFailedInitialize();
      return false;
    }
  } else if (!CreateSDLWindow(windowFlags)) {
    CleanupFailedInitialize();
    return false;
  }

  if (!gContext->loadedWidthHeight) {
    // force user scale if window scale is smaller
    if (windowScale <= 0.5) {
      gContext->userScale = 50;
    } else if (windowScale <= 0.75) {
      gContext->userScale = 75;
    }
    if (windowScale != 1.0) {
      for (auto&& func : gContext->windowScalers) {
        func(windowScale);
      }
    }
  }

  if (!InitRenderer(windowFlags, rendererPreference)) {
    CleanupFailedInitialize();
    return false;
  }

  SetDefaultFontByName(gContext->defaultFontName);

  // Update window settings
  if (gContext->xPos != -1 && gContext->yPos != -1) {
    // check to make sure the position isn't off-screen
    bool found = false;
    int displayCount = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&displayCount);
    if (displays) {
      for (int i = 0; i < displayCount; ++i) {
        SDL_Rect bounds;
        if (!SDL_GetDisplayUsableBounds(displays[i], &bounds)) {
          continue;
        }
        if (gContext->xPos >= bounds.x &&
            gContext->xPos < (bounds.x + bounds.w) &&
            gContext->yPos >= bounds.y &&
            gContext->yPos < (bounds.y + bounds.h)) {
          found = true;
          break;
        }
      }
      SDL_free(displays);
    }
    if (found) {
      SDL_SetWindowPosition(gContext->window, gContext->xPos, gContext->yPos);
    }
    SDL_ShowWindow(gContext->window);
  }

  if (gContext->maximized && !maximizeWindow) {
    SDL_MaximizeWindow(gContext->window);
  }

  // Update window settings
  if ((SDL_GetWindowFlags(gContext->window) & SDL_WINDOW_MAXIMIZED) == 0) {
    SDL_GetWindowSize(gContext->window, &gContext->width, &gContext->height);
  }

  // Set icons
  if (!gContext->icons.empty()) {
    auto baseIt =
        std::min_element(gContext->icons.begin(), gContext->icons.end(),
                         [](SDL_Surface* a, SDL_Surface* b) {
                           int aDist = (a->w > 32 ? a->w - 32 : 32 - a->w) +
                                       (a->h > 32 ? a->h - 32 : 32 - a->h);
                           int bDist = (b->w > 32 ? b->w - 32 : 32 - b->w) +
                                       (b->h > 32 ? b->h - 32 : 32 - b->h);
                           return aDist < bDist;
                         });
    std::iter_swap(gContext->icons.begin(), baseIt);
    SDL_Surface* icon = gContext->icons.front();
    for (size_t i = 1; i < gContext->icons.size(); ++i) {
      SDL_AddSurfaceAlternateImage(icon, gContext->icons[i]);
      SDL_DestroySurface(gContext->icons[i]);
    }
    SDL_SetWindowIcon(gContext->window, icon);
    SDL_DestroySurface(icon);
    gContext->icons.clear();
  }

  // Setup Dear ImGui style
  SetStyle(static_cast<Style>(gContext->style));

  // Load Fonts
  UpdateFontScale(GetWindowContentScale());
  LoadDefaultFont();

  return true;
}

static void ProcessImGuiSDLEvent(const SDL_Event& event) {
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
      event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
    // The ImGui SDL backend ignores button-event coordinates. Queue them as a
    // mouse-position event first so fast motion does not detach a click from
    // the cursor position reported by SDL for that button transition.
    SDL_Event motionEvent = {};
    motionEvent.type = SDL_EVENT_MOUSE_MOTION;
    motionEvent.motion.timestamp = event.button.timestamp;
    motionEvent.motion.windowID = event.button.windowID;
    motionEvent.motion.which = event.button.which;
    motionEvent.motion.x = event.button.x;
    motionEvent.motion.y = event.button.y;
    ImGui_ImplSDL3_ProcessEvent(&motionEvent);
  }

  ImGui_ImplSDL3_ProcessEvent(&event);
}

void gui::Main() {
  // Main loop
  double previousStartTime = 0.0;
  double nextFrameTime = 0.0;
  double previousFps = 0.0;
  while (!gContext->exit) {
    double startTime = GetTime();
    double framePeriod =
        previousStartTime > 0.0 ? startTime - previousStartTime : 0.0;
    previousStartTime = startTime;

    // Acquire before polling: Vulkan can block on image availability even
    // after SDL_WaitForGPUSwapchain() has finished waiting for GPU fences.
    GPUFrame gpuFrame;
    if (gRendererContext.backend == RendererBackend::GPU &&
        (SDL_GetWindowFlags(gContext->window) & SDL_WINDOW_MINIMIZED) == 0) {
      gpuFrame = AcquireGPUFrame();
    }

    // Poll and handle events (inputs, window resize, etc.)
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      for (auto&& handler : gContext->eventHandlers) {
        if (handler) {
          handler(event);
        }
      }
      ProcessImGuiSDLEvent(event);

      if (event.type == SDL_EVENT_QUIT) {
        gContext->exit = true;
      } else if (event.type >= SDL_EVENT_WINDOW_FIRST &&
                 event.type <= SDL_EVENT_WINDOW_LAST) {
        HandleWindowEvent(event.window);
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
            event.window.windowID == SDL_GetWindowID(gContext->window)) {
          gContext->exit = true;
        }
      }
    }
    CoalesceQueuedMouseMotionWheelEvents(framePeriod);

    bool windowMinimized =
        (SDL_GetWindowFlags(gContext->window) & SDL_WINDOW_MINIMIZED) != 0;

    gContext->isRendering = true;
    UpdateFontScale(GetWindowContentScale());
    RenderFrame(windowMinimized, gpuFrame);
    gContext->isRendering = false;

    auto& io = ImGui::GetIO();

    // custom saving
    if (gContext->saveSettings) {
      if (io.WantSaveIniSettings) {
        gContext->saveSettings(false);
        io.WantSaveIniSettings = false;  // reset flag
      }
    }

    if (windowMinimized) {
      previousFps = 0.0;
      SDL_Delay(10);
    } else if (double fps = GetFrameRateLimit(); fps > 0.0) {
      if (fps != previousFps) {
        nextFrameTime = startTime;
        previousFps = fps;
      }
      // Advance the deadline so sleep overshoot doesn't accumulate.
      nextFrameTime += 1.0 / fps;
      double now = GetTime();
      if (nextFrameTime < now) {
        // Drop overdue deadlines to avoid a burst of catch-up frames.
        nextFrameTime = now;
      }
      // Sleep before the next frame's acquisition and input polling.
      double sleepTime = nextFrameTime - now;
      if (sleepTime > 1e-6) {
        SDL_DelayPrecise(static_cast<Uint64>(sleepTime * SDL_NS_PER_SECOND));
      }
    } else {
      previousFps = 0.0;
    }
  }

  // Save (if custom save)
  if (gContext->saveSettings) {
    gContext->saveSettings(true);
  }

  ShutdownGuiSystem(!gContext->saveSettings && gContext->resetOnExit);
}

ImTextureID gui::CreateTexture(PixelFormat format, int width, int height,
                               const unsigned char* data) {
  if (gRendererContext.backend == RendererBackend::NONE || width <= 0 ||
      height <= 0) {
    return ImTextureID_Invalid;
  }

  if (gRendererContext.backend == RendererBackend::GPU) {
    SDL_GPUTextureCreateInfo textureInfo = {};
    textureInfo.type = SDL_GPU_TEXTURETYPE_2D;
    textureInfo.format = SDLGPUTextureFormat(format);
    textureInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    textureInfo.width = static_cast<uint32_t>(width);
    textureInfo.height = static_cast<uint32_t>(height);
    textureInfo.layer_count_or_depth = 1;
    textureInfo.num_levels = 1;
    textureInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;

    SDL_GPUTexture* texture =
        SDL_CreateGPUTexture(gContext->gpuDevice, &textureInfo);
    if (!texture) {
      return ImTextureID_Invalid;
    }

    if (!UploadGPUTexture(texture, width, height, data)) {
      SDL_ReleaseGPUTexture(gContext->gpuDevice, texture);
      return ImTextureID_Invalid;
    }

    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(texture));
  } else if (gRendererContext.backend == RendererBackend::SDL_RENDERER) {
    SDL_Texture* texture = SDL_CreateTexture(
        gRendererContext.sdlRenderer, SDLRendererTextureFormat(format),
        SDL_TEXTUREACCESS_STATIC, width, height);
    if (!texture) {
      return ImTextureID_Invalid;
    }
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);

    if (!UploadRendererTexture(texture, width, height, data)) {
      SDL_DestroyTexture(texture);
      return ImTextureID_Invalid;
    }

    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(texture));
  }

  return ImTextureID_Invalid;
}

void gui::UpdateTexture(ImTextureID texture, PixelFormat, int width, int height,
                        const unsigned char* data) {
  if (texture == ImTextureID_Invalid ||
      gRendererContext.backend == RendererBackend::NONE) {
    return;
  }

  if (gRendererContext.backend == RendererBackend::GPU) {
    UploadGPUTexture(reinterpret_cast<SDL_GPUTexture*>(texture), width, height,
                     data);
  } else if (gRendererContext.backend == RendererBackend::SDL_RENDERER) {
    UploadRendererTexture(reinterpret_cast<SDL_Texture*>(texture), width,
                          height, data);
  }
}

void gui::DeleteTexture(ImTextureID texture) {
  if (texture == ImTextureID_Invalid ||
      gRendererContext.backend == RendererBackend::NONE) {
    return;
  }

  if (gRendererContext.backend == RendererBackend::GPU) {
    SDL_ReleaseGPUTexture(gContext->gpuDevice,
                          reinterpret_cast<SDL_GPUTexture*>(texture));
  } else if (gRendererContext.backend == RendererBackend::SDL_RENDERER) {
    SDL_DestroyTexture(reinterpret_cast<SDL_Texture*>(texture));
  }
}

bool gui::AddIcon(const unsigned char* data, int len) {
  // Load from memory
  int width;
  int height;
  unsigned char* pixels =
      stbi_load_from_memory(data, len, &width, &height, nullptr, 4);
  if (!pixels) {
    return false;
  }

  SDL_Surface* surface =
      SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
  if (!surface) {
    stbi_image_free(pixels);
    return false;
  }

  if (!SDL_LockSurface(surface)) {
    SDL_DestroySurface(surface);
    stbi_image_free(pixels);
    return false;
  }

  auto* dst = static_cast<unsigned char*>(surface->pixels);
  for (int y = 0; y < height; ++y) {
    std::memcpy(dst + y * surface->pitch, pixels + y * width * 4, width * 4);
  }

  SDL_UnlockSurface(surface);
  stbi_image_free(pixels);
  gContext->icons.emplace_back(surface);
  return true;
}

void gui::EmitRendererInfo() {
  switch (gRendererContext.backend) {
    case RendererBackend::GPU: {
      const char* rendererName = SDL_GetGPUDeviceDriver(gContext->gpuDevice);
      ImGui::Text("Renderer: 3D (%s)",
                  rendererName && *rendererName ? rendererName : "unknown");
      const char* presentModeName = "unknown";
      switch (gRendererContext.presentMode) {
        case SDL_GPU_PRESENTMODE_VSYNC:
          presentModeName = "VSync";
          break;
        case SDL_GPU_PRESENTMODE_IMMEDIATE:
          presentModeName = "Immediate";
          break;
        case SDL_GPU_PRESENTMODE_MAILBOX:
          presentModeName = "Mailbox";
          break;
      }
      ImGui::Text("Presentation mode: %s", presentModeName);
      break;
    }
    case RendererBackend::SDL_RENDERER: {
      const char* rendererName =
          SDL_GetRendererName(gRendererContext.sdlRenderer);
      ImGui::Text("Renderer: 2D (%s)",
                  rendererName && *rendererName ? rendererName : "unknown");
      break;
    }
    default:
      ImGui::Text("Renderer: unavailable");
      break;
  }
}

bool gui::UpdateTextureFromImage(ImTextureID* texture, int width, int height,
                                 const unsigned char* data, int len) {
  // Load from memory
  int width2 = 0;
  int height2 = 0;
  unsigned char* imgData =
      stbi_load_from_memory(data, len, &width2, &height2, nullptr, 4);
  if (!imgData) {
    return false;
  }

  if (width2 == width && height2 == height) {
    UpdateTexture(*texture, PixelFormat::RGBA, width2, height2, imgData);
  } else {
    *texture = CreateTexture(PixelFormat::RGBA, width2, height2, imgData);
  }

  stbi_image_free(imgData);

  return true;
}

bool gui::CreateTextureFromFile(const char* filename, ImTextureID* out_texture,
                                int* out_width, int* out_height) {
  // Load from file
  int width = 0;
  int height = 0;
  unsigned char* data = stbi_load(filename, &width, &height, nullptr, 4);
  if (!data) {
    return false;
  }

  *out_texture = CreateTexture(PixelFormat::RGBA, width, height, data);
  if (out_width) {
    *out_width = width;
  }
  if (out_height) {
    *out_height = height;
  }

  stbi_image_free(data);

  return true;
}

bool gui::CreateTextureFromImage(const unsigned char* data, int len,
                                 ImTextureID* out_texture, int* out_width,
                                 int* out_height) {
  // Load from memory
  int width = 0;
  int height = 0;
  unsigned char* imgData =
      stbi_load_from_memory(data, len, &width, &height, nullptr, 4);
  if (!imgData) {
    return false;
  }

  *out_texture = CreateTexture(PixelFormat::RGBA, width, height, imgData);
  if (out_width) {
    *out_width = width;
  }
  if (out_height) {
    *out_height = height;
  }

  stbi_image_free(imgData);

  return true;
}

}  // namespace wpi
