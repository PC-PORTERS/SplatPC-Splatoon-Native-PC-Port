#include "GameManager/Window.hpp"

#include "Core/ScreenMode.hpp"
#include "Core/Settings.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/RenderApi.hpp"
#include "Mods/ModLoader.hpp"
#include "Online/OnlineIdentity.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Utils.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

namespace SplatPortEngine::Runtime::GameManager {

namespace Detail {

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
SDL_Window* Window{nullptr};
SDL_ThreadID ThreadId{0};
bool Borderless{false};
#endif

bool OverlayCursorEnabled() {
    const char* Value = std::getenv("SPLATPORT_OVERLAY_CURSOR");
    if (!Value || !*Value) Value = std::getenv("RBREW_OVERLAY_CURSOR");
    return Value && Value[0] == '1';
}

} // namespace Detail

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)

void* SdlWindowHandle() {
    return Detail::Window;
}

bool IsWindowThread() {
    return Detail::Window && SDL_GetCurrentThreadID() == Detail::ThreadId;
}

bool IsBorderlessWindow() {
    return Detail::Borderless;
}

bool ImGuiWantsCursor() {
    static const bool OverlayCursor = Detail::OverlayCursorEnabled();
    return Renderer::Ui::IsMenuOpen() || Renderer::Ui::IsStartupModalActive() ||
           Renderer::Ui::IsQuitConfirmationOpen() || (OverlayCursor && Renderer::Ui::IsPerfOverlayVisible());
}

void SyncOverlayMouseMode() {
    if (!Detail::Window) return;
    if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Tv || Mods::IsRelativeMouseInGamepad()) {
        SDL_SetWindowRelativeMouseMode(Detail::Window, !ImGuiWantsCursor());
    } else {
        SDL_SetWindowRelativeMouseMode(Detail::Window, false);
    }
}

void UpdateWindowTitle() {
    if (!Detail::Window) return;

    std::string ModTitle;
    if (Mods::CopyWindowTitleOverride(ModTitle)) {
        SDL_SetWindowTitle(Detail::Window, ModTitle.c_str());
        return;
    }

    const char* ModeStr = CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Tv ? "TV" : "Gamepad";
    const char* ExtraHint = Online::GetOnlineConfig().Online ? "F4=social" : "F11=window";

    char Title[256]{};
    std::snprintf(Title, sizeof(Title), "Splatoon | %s | Vulkan [F3=overlay | Tab=view | %s]", ModeStr, ExtraHint);
    SDL_SetWindowTitle(Detail::Window, Title);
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
    return Detail::Window && (SDL_GetWindowFlags(Detail::Window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void SetWindowBorderless(bool On) {
    if (!Detail::Window) return;

    Detail::Borderless = On;
    if (IsWindowFullscreen()) SDL_SetWindowFullscreen(Detail::Window, false);

    if (On) {
        SDL_Rect Rect{};
        const SDL_DisplayID Display = SDL_GetDisplayForWindow(Detail::Window);
        if (!Display || !SDL_GetDisplayBounds(Display, &Rect)) return;
        SDL_SetWindowBordered(Detail::Window, false);
        SDL_SetWindowPosition(Detail::Window, Rect.x, Rect.y);
        SDL_SetWindowSize(Detail::Window, Rect.w, Rect.h + 1);
    } else {
        SDL_SetWindowBordered(Detail::Window, true);
        SDL_SetWindowSize(Detail::Window, 1280, 720);
        SDL_SetWindowPosition(Detail::Window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }

    UpdateWindowTitle();
}

void SetWindowFullscreen(bool Full) {
    if (!Detail::Window || IsWindowFullscreen() == Full) return;

    if (!Full) {
        SDL_SetWindowFullscreen(Detail::Window, false);
        SDL_SetWindowBordered(Detail::Window, true);
        Detail::Borderless = false;
        SDL_SetWindowSize(Detail::Window, 1280, 720);
        SDL_SetWindowPosition(Detail::Window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    } else {
        Detail::Borderless = false;
        SDL_SetWindowFullscreen(Detail::Window, true);
    }

    UpdateWindowTitle();
}

bool OpenPlatformWindow() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK | SDL_INIT_HAPTIC | SDL_INIT_SENSOR)) {
        Utils::TraceLog(Utils::LogLevel::Error, "gx2", "SDL_Init failed: %s", SDL_GetError());
        return false;
    }

    const auto InitialSettings = Settings::Get();
    if (InitialSettings.Borderless) SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");

    const SDL_DisplayMode* Desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (!Desktop || Desktop->w <= 0 || Desktop->h <= 0) return false;

    Detail::Window = SDL_CreateWindow("Splatoon", Desktop->w, Desktop->h,
                                      SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                          SDL_WINDOW_FULLSCREEN);
    if (!Detail::Window) {
        Utils::TraceLog(Utils::LogLevel::Error, "gx2", "SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }

    Renderer::Gx2::SetAsyncWindow(Detail::Window);
    Detail::ThreadId = SDL_GetCurrentThreadID();

    SDL_RaiseWindow(Detail::Window);
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_SetWindowRelativeMouseMode(Detail::Window, !ImGuiWantsCursor());
    if (ImGuiWantsCursor()) SDL_ShowCursor();
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);

    CurrentScreenMode.store(ScreenMode::Tv, std::memory_order_relaxed);
    UpdateWindowTitle();

    if (!InitialSettings.Fullscreen) {
        SetWindowFullscreen(false);
        if (InitialSettings.Borderless) SetWindowBorderless(true);
    }

    Renderer::Ui::NoteBorderlessState(Detail::Borderless);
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

    if (Detail::Window) {
        SDL_DestroyWindow(Detail::Window);
        Detail::Window = nullptr;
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
void SetWindowBorderless(bool) {}
void SetWindowFullscreen(bool) {}

bool IsWindowFullscreen() {
    return false;
}

bool OpenPlatformWindow() {
    return false;
}

void ClosePlatformWindow() {}

#endif

} // namespace SplatPortEngine::Runtime::GameManager
