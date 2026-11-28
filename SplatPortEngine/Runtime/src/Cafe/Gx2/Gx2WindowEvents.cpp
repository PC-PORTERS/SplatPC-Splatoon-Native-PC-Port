#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Cafe/NnNfp.hpp"
#include "Cafe/Vpad.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/ScreenMode.hpp"
#include "Core/Settings.hpp"
#include "Gx2/RenderApi.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)

static void MapMouseToTouch(int Mx, int My) {
    auto* Win = static_cast<SDL_Window*>(SdlWindowHandle());
    if (!Win) return;
    int Ww = 0, Wh = 0;
    SDL_GetWindowSize(Win, &Ww, &Wh);
    if (Ww <= 1 || Wh <= 1) return;
    Mx = std::clamp(Mx, 0, Ww - 1);
    My = std::clamp(My, 0, Wh - 1);
    CurrentTouchState.X = static_cast<uint16_t>((Mx * 853) / (Ww - 1));
    CurrentTouchState.Y = static_cast<uint16_t>((My * 479) / (Wh - 1));
}

[[noreturn]] void CloseRequested() {
    Utils::TraceLog(Utils::LogLevel::Info, "gx2", "Window close requested");
    Mods::ShutdownMods();
    Renderer::Gx2::WaitCacheWrites(2000u);
    std::fflush(nullptr);
    std::_Exit(0);
}

void PumpWindowMessages() {
    if (!IsWindowThread()) return;
    static Uint64 LastPump = 0;
    const Uint64 Now = SDL_GetTicks();
    if (Now - LastPump < 50u) return;
    LastPump = Now;
    SDL_PumpEvents();
    if (SDL_PeepEvents(nullptr, 0, SDL_PEEKEVENT, SDL_EVENT_QUIT, SDL_EVENT_QUIT) > 0) CloseRequested();
}

void PollPlatformEvents() {
    auto* Win = static_cast<SDL_Window*>(SdlWindowHandle());
    if (!Win) return;
    CheckControllerHotplugPeriodic();
    if (NfpConsumeSearchStarted()) {
        Renderer::Ui::OpenSettingsTab("amiibo");
        Renderer::Ui::SetMenuOpen(true);
    }
    SDL_Event Ev{};
    while (SDL_PollEvent(&Ev)) {
        if (Mods::OnSdlEvent(&Ev)) continue;
        Renderer::Ui::ProcessSdlEvent(Ev);
        if (Renderer::Ui::HandleMenuSdlEvent(Ev)) continue;
        switch (Ev.type) {
        case SDL_EVENT_GAMEPAD_ADDED: OnControllerDeviceAdded(static_cast<int>(Ev.gdevice.which)); break;
        case SDL_EVENT_GAMEPAD_REMOVED: OnControllerDeviceRemoved(static_cast<int>(Ev.gdevice.which)); break;
        case SDL_EVENT_QUIT:
            if (!Settings::GConfirmQuit.load(std::memory_order_relaxed) || Renderer::Ui::IsQuitConfirmationOpen()) {
                CloseRequested();
            } else {
                Renderer::Ui::OpenQuitConfirmation();
            }
            break;
        case SDL_EVENT_KEY_DOWN:
            if (Ev.key.repeat) break;
            if (Ev.key.scancode == SDL_SCANCODE_TAB) {
                const bool IsTv = CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Tv;
                ApplyScreenMode(IsTv ? SPLATMOD_SCREEN_GAMEPAD : SPLATMOD_SCREEN_TV);
            } else if (Ev.key.scancode == SDL_SCANCODE_F11) {
                auto S = Settings::Get();
                S.Fullscreen = !IsWindowFullscreen();
                S.Borderless = false;
                Renderer::Ui::NoteBorderlessState(false);
                SetWindowFullscreen(S.Fullscreen);
                Settings::Set(S);
            } else if (Ev.key.scancode == SDL_SCANCODE_F3) {
                auto S = Settings::Get();
                S.FpsOverlay = !Renderer::Ui::IsPerfOverlayVisible();
                Renderer::Ui::SetPerfOverlayVisible(S.FpsOverlay);
                SyncOverlayMouseMode();
                Settings::Set(S);
            } else if (Ev.key.scancode == SDL_SCANCODE_F4) {
                Renderer::Ui::ToggleSettingsTab("Friends");
                Renderer::Ui::SetMenuOpen(!Renderer::Ui::IsMenuOpen());
            } else if (Ev.key.scancode == SDL_SCANCODE_F12) {
                Renderer::Gx2::RequestPhoto();
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad &&
                !Mods::IsRelativeMouseInGamepad() && Ev.button.button == SDL_BUTTON_LEFT) {
                MapMouseToTouch(static_cast<int>(Ev.button.x), static_cast<int>(Ev.button.y));
                CurrentTouchState.Touched = true;
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad &&
                !Mods::IsRelativeMouseInGamepad() && Ev.button.button == SDL_BUTTON_LEFT) {
                CurrentTouchState.Touched = false;
            }
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad &&
                !Mods::IsRelativeMouseInGamepad() && CurrentTouchState.Touched) {
                MapMouseToTouch(static_cast<int>(Ev.motion.x), static_cast<int>(Ev.motion.y));
            }
            break;
        default: break;
        }
    }
    bool ReqFull = false, ReqBorderless = false;
    if (Renderer::Ui::ConsumeFullscreenRequest(ReqFull)) SetWindowFullscreen(ReqFull);
    if (Renderer::Ui::ConsumeBorderlessRequest(ReqBorderless)) {
        if (ReqBorderless)
            SetWindowBorderless(true);
        else if (IsBorderlessWindow()) {
            SetWindowFullscreen(false);
            SetWindowBorderless(false);
        }
    }
    if (Renderer::Ui::ConsumeQuitRequest() || Mods::ConsumeQuitRequest()) CloseRequested();
    if (Mods::ConsumeWindowTitleChanged()) UpdateWindowTitle();
    if (Mods::ConsumeRelativeMouseChanged()) SyncOverlayMouseMode();
    if (int ReqMode = SPLATMOD_SCREEN_TV; Mods::ConsumeScreenModeRequest(&ReqMode)) ApplyScreenMode(ReqMode);
    if (Renderer::Ui::ConsumeMenuChanged() || Renderer::Ui::ConsumeStartupModalChanged()) SyncOverlayMouseMode();
    Renderer::Ui::NoteFullscreenState(IsWindowFullscreen());
}

void PresentToWindow(bool GamepadMode) {
    void* Win = SdlWindowHandle();
    if (!Win) return;
    if (Renderer::Gx2::IsAsyncQueueActive()) {
        struct PresentWork final : Renderer::Gx2::AsyncWork {
            void* WinPtr;
            bool Gp;
            std::atomic<bool>* Done;
            PresentWork(void* W, bool G, std::atomic<bool>* D) : WinPtr(W), Gp(G), Done(D) {}
            bool Replayable() const override { return false; }
            void Run() override {
                Renderer::Gx2::PresentFrame(WinPtr, Gp);
                Done->store(true, std::memory_order_release);
                Done->notify_all();
            }
        };
        std::atomic<bool> Done{false};
        Renderer::Gx2::PostAsyncWork(std::make_unique<PresentWork>(Win, GamepadMode, &Done), ThreadCoreSlot);
        while (!Done.load(std::memory_order_acquire)) Done.wait(false, std::memory_order_acquire);
    } else {
        Renderer::Gx2::RunOnRenderThread(
            true, [&]() { Renderer::Gx2::PresentFrame(Win, GamepadMode); }, ThreadCoreSlot);
    }
}

#else

[[noreturn]] void CloseRequested() {
    std::_Exit(0);
}
void PumpWindowMessages() {}
void PollPlatformEvents() {}
void PresentToWindow(bool) {}

#endif

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
