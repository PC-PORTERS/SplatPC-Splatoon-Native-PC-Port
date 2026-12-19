#include "GameManager/Events.hpp"

#include "GameManager/Window.hpp"
#include "Cafe/NnNfp.hpp"
#include "Cafe/Vpad.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/OsCommon.hpp"
#include "Core/ScreenMode.hpp"
#include "Core/Settings.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/RenderApi.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

namespace SplatPortEngine::Runtime::GameManager {

namespace Detail {

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
void MapMouseToTouch(int MouseX, int MouseY) {
    auto* Window = static_cast<SDL_Window*>(SdlWindowHandle());
    if (!Window) return;

    int Width = 0;
    int Height = 0;
    SDL_GetWindowSize(Window, &Width, &Height);
    if (Width <= 1 || Height <= 1) return;

    MouseX = std::clamp(MouseX, 0, Width - 1);
    MouseY = std::clamp(MouseY, 0, Height - 1);
    CurrentTouchState.X = static_cast<uint16_t>((MouseX * 853) / (Width - 1));
    CurrentTouchState.Y = static_cast<uint16_t>((MouseY * 479) / (Height - 1));
}
#endif

} // namespace Detail

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)

[[noreturn]] void CloseRequested() {
    Utils::TraceLog(Utils::LogLevel::Info, "gx2", "Window close requested");
    Renderer::Gx2::StopRenderThread();
    Renderer::Gx2::FinishGpuWork();
    Mods::ShutdownMods();
    Renderer::Gx2::ShutdownRenderer();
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
    auto* Window = static_cast<SDL_Window*>(SdlWindowHandle());
    if (!Window) return;

    Cafe::CheckControllerHotplugPeriodic();

    if (Cafe::NfpConsumeSearchStarted()) {
        Renderer::Ui::OpenSettingsTab("amiibo");
        Renderer::Ui::SetMenuOpen(true);
    }

    SDL_Event Event{};
    while (SDL_PollEvent(&Event)) {
        if (Mods::OnSdlEvent(&Event)) continue;
        Renderer::Ui::ProcessSdlEvent(Event);
        if (Renderer::Ui::HandleMenuSdlEvent(Event)) continue;

        switch (Event.type) {
        case SDL_EVENT_GAMEPAD_ADDED: Cafe::OnControllerDeviceAdded(static_cast<int>(Event.gdevice.which)); break;
        case SDL_EVENT_GAMEPAD_REMOVED: Cafe::OnControllerDeviceRemoved(static_cast<int>(Event.gdevice.which)); break;
        case SDL_EVENT_QUIT:
            if (!Settings::GConfirmQuit.load(std::memory_order_relaxed) || Renderer::Ui::IsQuitConfirmationOpen()) {
                CloseRequested();
            } else {
                Renderer::Ui::OpenQuitConfirmation();
            }
            break;

        case SDL_EVENT_KEY_DOWN: {
            if (Event.key.repeat) break;

            if (Event.key.scancode == SDL_SCANCODE_TAB) {
                const bool IsTv = CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Tv;
                ApplyScreenMode(IsTv ? SPLATMOD_SCREEN_GAMEPAD : SPLATMOD_SCREEN_TV);
            } else if (Event.key.scancode == SDL_SCANCODE_F11) {
                auto Current = Settings::Get();
                Current.Fullscreen = !IsWindowFullscreen();
                Current.Borderless = false;
                Renderer::Ui::NoteBorderlessState(false);
                SetWindowFullscreen(Current.Fullscreen);
                Settings::Set(Current);
            } else if (Event.key.scancode == SDL_SCANCODE_F3) {
                auto Current = Settings::Get();
                Current.FpsOverlay = !Renderer::Ui::IsPerfOverlayVisible();
                Renderer::Ui::SetPerfOverlayVisible(Current.FpsOverlay);
                SyncOverlayMouseMode();
                Settings::Set(Current);
            } else if (Event.key.scancode == SDL_SCANCODE_F4) {
                Renderer::Ui::ToggleSettingsTab("Friends");
            } else if (Event.key.scancode == SDL_SCANCODE_F12) {
                Renderer::Gx2::RequestPhoto();
            }
            break;
        }

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad &&
                !Mods::IsRelativeMouseInGamepad() && Event.button.button == SDL_BUTTON_LEFT) {
                Detail::MapMouseToTouch(static_cast<int>(Event.button.x), static_cast<int>(Event.button.y));
                CurrentTouchState.Touched = true;
            }
            break;

        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad &&
                !Mods::IsRelativeMouseInGamepad() && Event.button.button == SDL_BUTTON_LEFT) {
                CurrentTouchState.Touched = false;
            }
            break;

        case SDL_EVENT_MOUSE_MOTION:
            if (CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad &&
                !Mods::IsRelativeMouseInGamepad() && CurrentTouchState.Touched) {
                Detail::MapMouseToTouch(static_cast<int>(Event.motion.x), static_cast<int>(Event.motion.y));
            }
            break;

        default: break;
        }
    }

    bool FullRequest = false;
    bool BorderlessRequest = false;
    if (Renderer::Ui::ConsumeFullscreenRequest(FullRequest)) SetWindowFullscreen(FullRequest);

    if (Renderer::Ui::ConsumeBorderlessRequest(BorderlessRequest)) {
        if (BorderlessRequest) {
            SetWindowBorderless(true);
        } else if (IsBorderlessWindow()) {
            SetWindowFullscreen(false);
            SetWindowBorderless(false);
        }
    }

    if (Mods::ConsumeCloseMenuRequest()) Renderer::Ui::SetMenuOpen(false);
    if (uint64_t ModPageHandle = 0; Mods::ConsumeOpenMenuPageRequest(&ModPageHandle)) {
        Renderer::Ui::OpenModPage(ModPageHandle);
    }
    if (Renderer::Ui::ConsumeQuitRequest() || Mods::ConsumeQuitRequest()) CloseRequested();
    if (Mods::ConsumeWindowTitleChanged()) UpdateWindowTitle();
    if (Mods::ConsumeRelativeMouseChanged()) SyncOverlayMouseMode();

    if (int ModeRequest = SPLATMOD_SCREEN_TV; Mods::ConsumeScreenModeRequest(&ModeRequest))
        ApplyScreenMode(ModeRequest);
    static bool PrevQuitOpen = false;
    const bool QuitOpen = Renderer::Ui::IsQuitConfirmationOpen();
    if (Renderer::Ui::ConsumeMenuChanged() || Renderer::Ui::ConsumeStartupModalChanged() || QuitOpen != PrevQuitOpen) {
        PrevQuitOpen = QuitOpen;
        SyncOverlayMouseMode();
    }

    Renderer::Ui::NoteFullscreenState(IsWindowFullscreen());
}

void PresentToWindow(bool GamepadMode) {
    void* Window = SdlWindowHandle();
    if (!Window) return;

    if (Renderer::Gx2::IsAsyncQueueActive()) {
        struct PresentWork final : Renderer::Gx2::AsyncWork {
            void* Target;
            bool Gamepad;
            std::atomic<bool>* Done;

            PresentWork(void* Window, bool IsGamepad, std::atomic<bool>* Signal)
                : Target(Window), Gamepad(IsGamepad), Done(Signal) {}

            bool Replayable() const override { return false; }

            void Run() override {
                Renderer::Gx2::PresentFrame(Target, Gamepad);
                Done->store(true, std::memory_order_release);
                Done->notify_all();
            }
        };

        std::atomic<bool> Done{false};
        Renderer::Gx2::PostAsyncWork(std::make_unique<PresentWork>(Window, GamepadMode, &Done), Cafe::ThreadCoreSlot);
        while (!Done.load(std::memory_order_acquire)) Done.wait(false, std::memory_order_acquire);
    } else {
        Renderer::Gx2::RunOnRenderThread(
            true, [&]() { Renderer::Gx2::PresentFrame(Window, GamepadMode); }, Cafe::ThreadCoreSlot);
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

} // namespace SplatPortEngine::Runtime::GameManager
