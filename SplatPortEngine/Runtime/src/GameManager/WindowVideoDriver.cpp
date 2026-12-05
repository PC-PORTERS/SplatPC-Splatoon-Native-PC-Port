#include "GameManager/WindowDetail.hpp"

#include "Utils.hpp"

#include <cstring>
#include <string>

#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace SplatPortEngine::Runtime::GameManager::Detail {

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)

static bool IsRenderDocActive() {
    if (Utils::IsEnv({"ENABLE_VULKAN_RENDERDOC_CAPTURE", "RENDERDOC_CAPOPTS", "RENDERDOC_DEBUG_LOG_FILE",
                      "RENDERDOC_CAPFILE"})) {
        return true;
    }

#if defined(__linux__)
    const std::string Preload = Utils::GetEnv("LD_PRELOAD");
    if (Preload.find("renderdoc") != std::string::npos) return true;

    if (void* Handle = dlopen("librenderdoc.so", RTLD_NOW | RTLD_NOLOAD)) {
        dlclose(Handle);
        return true;
    }
#endif

    return false;
}

static bool CanFallbackToX11() {
#if defined(__linux__)
    return !Utils::IsEnv("SDL_VIDEODRIVER") && Utils::IsEnv("DISPLAY");
#else
    return false;
#endif
}

static bool IsWaylandDriverActive() {
    const char* Driver = SDL_GetCurrentVideoDriver();
    return Driver && std::strcmp(Driver, "wayland") == 0;
}

static SDL_Window* TryCreateWindow(const char* Title, bool Fullscreen) {
    SDL_WindowFlags Flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    int Width = 1280;
    int Height = 720;

    if (Fullscreen) {
        const SDL_DisplayMode* Desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
        if (!Desktop || Desktop->w <= 0 || Desktop->h <= 0) return nullptr;
        Width = Desktop->w;
        Height = Desktop->h;
        Flags |= SDL_WINDOW_FULLSCREEN;
    }

    return SDL_CreateWindow(Title, Width, Height, Flags);
}

bool InitSdlWithVulkanVideoFallback() {
    constexpr SDL_InitFlags Flags =
        SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK | SDL_INIT_HAPTIC | SDL_INIT_SENSOR;

    bool AppliedX11Hint = false;
    if (IsRenderDocActive() && CanFallbackToX11()) {
        // RenderDoc strips VK_KHR_wayland_surface on Linux; X11/XWayland exposes VK_KHR_xcb_surface.
        Utils::TraceLog(Utils::LogLevel::Info, "gx2",
                        "RenderDoc detected; selecting SDL x11 video driver for Vulkan compatibility");
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
        AppliedX11Hint = true;
    }

    if (SDL_Init(Flags)) return true;

    if (AppliedX11Hint) {
        Utils::TraceLog(Utils::LogLevel::Warning, "gx2",
                        "SDL_Init failed with x11 hint (%s); retrying default video driver", SDL_GetError());
        SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
        if (SDL_Init(Flags)) return true;
    }

    Utils::TraceLog(Utils::LogLevel::Error, "gx2", "SDL_Init failed: %s", SDL_GetError());
    return false;
}

SDL_Window* CreateVulkanPlatformWindow(const char* Title, bool Fullscreen) {
    SDL_Window* Window = TryCreateWindow(Title, Fullscreen);
    if (Window) return Window;

    const std::string FirstError = SDL_GetError();
    if (IsWaylandDriverActive() && CanFallbackToX11()) {
        Utils::TraceLog(Utils::LogLevel::Warning, "gx2",
                        "SDL_CreateWindow failed on Wayland (%s); retrying with x11 video driver", FirstError.c_str());
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
        if (SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            Window = TryCreateWindow(Title, Fullscreen);
            if (Window) return Window;
        }
    }

    Utils::TraceLog(Utils::LogLevel::Error, "gx2", "SDL_CreateWindow failed: %s", SDL_GetError());
    return nullptr;
}

#endif

} // namespace SplatPortEngine::Runtime::GameManager::Detail
