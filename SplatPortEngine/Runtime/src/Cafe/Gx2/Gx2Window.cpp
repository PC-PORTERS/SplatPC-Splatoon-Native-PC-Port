#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/ScreenMode.hpp"
#include "Core/Settings.hpp"
#include "Gx2/RenderApi.hpp"
#include "Mods/ModLoader.hpp"
#include "Online/OnlineIdentity.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#if defined(SPLATPORT_HAVE_SDL2) || defined(HAVE_SDL2)
#include <SDL2/SDL.h>
#endif

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

#if defined(SPLATPORT_HAVE_SDL2) || defined(HAVE_SDL2)

static SDL_Window* SdlWindow = nullptr;
static SDL_threadID WindowThreadId = 0;
static bool BorderlessState = false;

void* SdlWindowHandle() {
    return SdlWindow;
}
bool IsWindowThread() {
    return SdlWindow && SDL_ThreadID() == WindowThreadId;
}
bool IsBorderlessWindow() {
    return BorderlessState;
}

static bool ImGuiWantsCursor() {
    static const bool OverlayCursor = [] {
        const char* V = std::getenv("SPLATPORT_OVERLAY_CURSOR");
        if (!V || !*V) V = std::getenv("RBREW_OVERLAY_CURSOR");
        return V && V[0] == '1';
    }();
    return Renderer::Ui::IsMenuOpen() || Renderer::Ui::IsStartupModalActive() ||
           Renderer::Ui::IsQuitConfirmationOpen() || (OverlayCursor && Renderer::Ui::IsPerfOverlayVisible());
}

void SyncOverlayMouseMode() {
    if (!SdlWindow) return;
    if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Tv || Mods::IsRelativeMouseInGamepad()) {
        SDL_SetRelativeMouseMode(ImGuiWantsCursor() ? SDL_FALSE : SDL_TRUE);
    } else {
        SDL_SetRelativeMouseMode(SDL_FALSE);
    }
}

void UpdateWindowTitle() {
    if (!SdlWindow) return;
    std::string ModTitle;
    if (Mods::CopyWindowTitleOverride(ModTitle)) {
        SDL_SetWindowTitle(SdlWindow, ModTitle.c_str());
        return;
    }
    const char* ModeStr = CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Tv ? "TV" : "Gamepad";
    const char* ExtraHint = Online::GetOnlineConfig().Online ? "F4=social" : "F11=window";
    char Title[256]{};
    std::snprintf(Title, sizeof(Title), "Splatoon | %s | Vulkan [F3=overlay | Tab=view | %s]", ModeStr, ExtraHint);
    SDL_SetWindowTitle(SdlWindow, Title);
}

void ApplyScreenMode(int Mode) {
    const ScreenMode Next = Mode == SPLATMOD_SCREEN_GAMEPAD ? ScreenMode::Gamepad : ScreenMode::Tv;
    CurrentScreenMode.store(Next, std::memory_order_relaxed);
    Mods::NoteScreenMode(Mode);
    SyncOverlayMouseMode();
    CurrentTouchState = {};
    UpdateWindowTitle();
}

bool IsWindowFullscreen() {
    return SdlWindow && (SDL_GetWindowFlags(SdlWindow) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
}

void SetWindowBorderless(bool On) {
    if (!SdlWindow) return;
    BorderlessState = On;
    if (IsWindowFullscreen()) SDL_SetWindowFullscreen(SdlWindow, 0);
    if (On) {
        SDL_Rect Rect{};
        const int Display = std::max(SDL_GetWindowDisplayIndex(SdlWindow), 0);
        if (SDL_GetDisplayBounds(Display, &Rect) != 0) return;
        SDL_SetWindowBordered(SdlWindow, SDL_FALSE);
        SDL_SetWindowPosition(SdlWindow, Rect.x, Rect.y);
        SDL_SetWindowSize(SdlWindow, Rect.w, Rect.h + 1);
    } else {
        SDL_SetWindowBordered(SdlWindow, SDL_TRUE);
        SDL_SetWindowSize(SdlWindow, 1280, 720);
        SDL_SetWindowPosition(SdlWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    UpdateWindowTitle();
}

void SetWindowFullscreen(bool Full) {
    if (!SdlWindow || IsWindowFullscreen() == Full) return;
    if (!Full) {
        SDL_SetWindowFullscreen(SdlWindow, 0);
        SDL_SetWindowBordered(SdlWindow, SDL_TRUE);
        BorderlessState = false;
        SDL_SetWindowSize(SdlWindow, 1280, 720);
        SDL_SetWindowPosition(SdlWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    } else {
        BorderlessState = false;
        SDL_SetWindowFullscreen(SdlWindow, SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
    UpdateWindowTitle();
}

bool OpenPlatformWindow() {
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_HAPTIC | SDL_INIT_SENSOR) !=
        0) {
        Utils::TraceLog(Utils::LogLevel::Error, "gx2", "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    const auto InitialSettings = Settings::Get();
    if (InitialSettings.Borderless) SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_DisplayMode Desktop{};
    if (SDL_GetDesktopDisplayMode(0, &Desktop) != 0 || Desktop.w <= 0 || Desktop.h <= 0) return false;

    SdlWindow = SDL_CreateWindow("Splatoon", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, Desktop.w, Desktop.h,
                                 SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                     SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!SdlWindow) {
        Utils::TraceLog(Utils::LogLevel::Error, "gx2", "SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }
    Renderer::Gx2::SetAsyncWindow(SdlWindow);
    WindowThreadId = SDL_ThreadID();
    SDL_RaiseWindow(SdlWindow);
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    SDL_SetRelativeMouseMode(ImGuiWantsCursor() ? SDL_FALSE : SDL_TRUE);
    if (ImGuiWantsCursor()) SDL_ShowCursor(SDL_ENABLE);
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    CurrentScreenMode.store(ScreenMode::Tv, std::memory_order_relaxed);
    UpdateWindowTitle();

    if (!InitialSettings.Fullscreen) {
        SetWindowFullscreen(false);
        if (InitialSettings.Borderless) SetWindowBorderless(true);
    }
    Renderer::Ui::NoteBorderlessState(BorderlessState);
    Renderer::Ui::SetPerfOverlayVisible(InitialSettings.FpsOverlay);
    Renderer::Ui::SetSimpleOverlayVisible(InitialSettings.SimpleOverlay);
    Renderer::Ui::NoteFullscreenState(IsWindowFullscreen());
    Renderer::Gx2::InitRenderer();
    Renderer::Gx2::StartRenderThread();
    Renderer::Gx2::StartSplashWarmup();
    return true;
}

void ClosePlatformWindow() {
    Renderer::Gx2::StopRenderThread();
    Renderer::Gx2::ShutdownRenderer();
    if (SdlWindow) {
        SDL_DestroyWindow(SdlWindow);
        SdlWindow = nullptr;
    }
    SDL_Quit();
}

#else

void* SdlWindowHandle() {
    return nullptr;
}
bool IsWindowThread() {
    return false;
}
bool IsBorderlessWindow() {
    return false;
}
void SyncOverlayMouseMode() {}
void UpdateWindowTitle() {}
void ApplyScreenMode(int) {}
bool IsWindowFullscreen() {
    return false;
}
void SetWindowBorderless(bool) {}
void SetWindowFullscreen(bool) {}
bool OpenPlatformWindow() {
    return false;
}
void ClosePlatformWindow() {}

#endif

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
