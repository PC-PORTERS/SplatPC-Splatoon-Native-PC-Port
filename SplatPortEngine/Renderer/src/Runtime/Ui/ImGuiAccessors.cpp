#include "Runtime/Ui/ImGuiDetail.hpp"

#include <chrono>

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

OverlayState& GetOverlayState() {
    static OverlayState State;
    return State;
}

} // namespace Detail

void ProcessSdlEvent(const SDL_Event& Event) {
    auto& S = Detail::GetOverlayState();
    if (S.InputCaptureActive.load(std::memory_order_acquire) && IsMenuOpen()) {
        if (Event.type == SDL_EVENT_KEY_DOWN || Event.type == SDL_EVENT_TEXT_INPUT ||
            Event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || Event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
            Event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
            return;
        }
    }
    std::lock_guard Lock(S.EventMutex);
    if (S.Events.size() < 256u) S.Events.push_back(Event);
}

bool HandleMenuSdlEvent(const SDL_Event& Event) {
    auto& S = Detail::GetOverlayState();

    bool TriggerRisingEdge = false;
    if (Event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
        (Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || Event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
        const int Idx = (Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) ? 0 : 1;
        const bool NowHeld = Event.gaxis.value > 16384;
        TriggerRisingEdge = (!S.PrevTriggerHeld[Idx] && NowHeld);
        S.PrevTriggerHeld[Idx] = NowHeld;
    }

    if (Event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        if (S.InputCaptureActive.load(std::memory_order_relaxed)) SetInputCaptureActive(false);
    }

    if (S.InputCaptureActive.load(std::memory_order_acquire) && IsMenuOpen()) {
        const bool IsKeyDown = Event.type == SDL_EVENT_KEY_DOWN && !Event.key.repeat;
        const bool IsMouseDown = Event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        const bool IsPadDown = Event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        if (IsKeyDown || IsMouseDown || IsPadDown || TriggerRisingEdge) {
            std::lock_guard Lock(S.CaptureMutex);
            if (S.CapturedEvents.size() < 64u) S.CapturedEvents.push_back(Event);
            return true;
        }
        return Event.type == SDL_EVENT_KEY_DOWN || Event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    }

    if (Event.type == SDL_EVENT_KEY_DOWN && !Event.key.repeat && Event.key.scancode == SDL_SCANCODE_ESCAPE) {
        if (S.QuitConfirmOpen.load(std::memory_order_relaxed)) {
            S.CancelQuitConfirm.store(true, std::memory_order_relaxed);
            return true;
        }
        SetMenuOpen(!IsMenuOpen());
        return true;
    }
    if (Event.type == SDL_EVENT_KEY_DOWN && !Event.key.repeat && Event.key.scancode == SDL_SCANCODE_F3) {
        SetPerfOverlayVisible(!IsPerfOverlayVisible());
        return true;
    }
    return IsMenuOpen() && (Event.type == SDL_EVENT_KEY_DOWN || Event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
}

void SetInputCaptureActive(bool Active) {
    auto& S = Detail::GetOverlayState();
    {
        std::lock_guard Lock(S.CaptureMutex);
        S.CapturedEvents.clear();
    }
    S.InputCaptureActive.store(Active, std::memory_order_release);
}

bool IsInputCaptureActive() {
    return Detail::GetOverlayState().InputCaptureActive.load(std::memory_order_acquire);
}

bool PollCapturedSdlEvent(SDL_Event& OutEvent) {
    auto& S = Detail::GetOverlayState();
    std::lock_guard Lock(S.CaptureMutex);
    if (S.CapturedEvents.empty()) return false;
    OutEvent = S.CapturedEvents.front();
    S.CapturedEvents.erase(S.CapturedEvents.begin());
    return true;
}

void SetMenuOpen(bool Open) {
    auto& S = Detail::GetOverlayState();
    if (!Open) SetInputCaptureActive(false);
    if (S.MenuOpen.exchange(Open, std::memory_order_relaxed) == Open) return;
    S.MenuChanged.store(true, std::memory_order_relaxed);
    if (!Open) S.BlockUntilReleased.store(true, std::memory_order_relaxed);
}

bool IsMenuOpen() {
    return Detail::GetOverlayState().MenuOpen.load(std::memory_order_relaxed);
}
bool ConsumeMenuChanged() {
    return Detail::GetOverlayState().MenuChanged.exchange(false, std::memory_order_relaxed);
}

bool DoesMenuBlockInput(bool AnyInputHeld) {
    static std::chrono::steady_clock::time_point ClosedAt{};
    static bool WasOpen = false;
    auto& S = Detail::GetOverlayState();
    if (S.MenuOpen.load(std::memory_order_relaxed)) {
        WasOpen = true;
        return true;
    }
    if (WasOpen) {
        ClosedAt = std::chrono::steady_clock::now();
        WasOpen = false;
    }
    const bool Blocked = S.BlockUntilReleased.load(std::memory_order_relaxed);
    if (Blocked && (!AnyInputHeld || std::chrono::steady_clock::now() - ClosedAt > std::chrono::milliseconds(500))) {
        S.BlockUntilReleased.store(false, std::memory_order_relaxed);
    }
    return Blocked;
}

bool ConsumeFullscreenRequest(bool& OutFullscreen) {
    auto& S = Detail::GetOverlayState();
    if (!S.FullscreenRequested.exchange(false, std::memory_order_relaxed)) return false;
    OutFullscreen = S.FullscreenValue.load(std::memory_order_relaxed);
    return true;
}

bool ConsumeBorderlessRequest(bool& OutBorderless) {
    auto& S = Detail::GetOverlayState();
    if (!S.BorderlessRequested.exchange(false, std::memory_order_relaxed)) return false;
    OutBorderless = S.BorderlessValue.load(std::memory_order_relaxed);
    return true;
}

bool ConsumeQuitRequest() {
    return Detail::GetOverlayState().QuitRequested.exchange(false, std::memory_order_relaxed);
}
void NoteFullscreenState(bool Fullscreen) {
    Detail::GetOverlayState().FullscreenMirror.store(Fullscreen);
}
void NoteBorderlessState(bool Borderless) {
    Detail::GetOverlayState().BorderlessMirror.store(Borderless);
}

void SetPerfOverlayVisible(bool Visible) {
    auto& S = Detail::GetOverlayState();
    if (S.PerfVisible.exchange(Visible, std::memory_order_relaxed) != Visible) S.PerfChanged.store(true);
}

bool IsPerfOverlayVisible() {
    return Detail::GetOverlayState().PerfVisible.load(std::memory_order_relaxed);
}
bool ConsumePerfVisibilityChanged() {
    return Detail::GetOverlayState().PerfChanged.exchange(false);
}

void SetSimpleOverlayVisible(bool Visible) {
    auto& S = Detail::GetOverlayState();
    if (S.SimpleVisible.exchange(Visible, std::memory_order_relaxed) != Visible) S.SimpleChanged.store(true);
}

bool IsSimpleOverlayVisible() {
    return Detail::GetOverlayState().SimpleVisible.load(std::memory_order_relaxed);
}
bool ConsumeSimpleOverlayChanged() {
    return Detail::GetOverlayState().SimpleChanged.exchange(false);
}

void OpenQuitConfirmation() {
    auto& S = Detail::GetOverlayState();
    if (!IsMenuOpen()) S.QuitOpenedFromGameplay.store(true, std::memory_order_relaxed);
    S.QuitConfirmRequested.store(true, std::memory_order_relaxed);
    S.QuitConfirmOpen.store(true, std::memory_order_relaxed);
    SetMenuOpen(true);
}

bool IsQuitConfirmationOpen() {
    return Detail::GetOverlayState().QuitConfirmOpen.load(std::memory_order_relaxed);
}

void SetStartupModal(SplatModMenuPageCallback Draw, void* User, bool Active) {
    auto& S = Detail::GetOverlayState();
    {
        std::lock_guard Lock(S.ExtensionsMutex);
        S.StartupModalDraw = Draw;
        S.StartupModalUser = User;
    }
    if (S.StartupModalOpen.exchange(Active, std::memory_order_relaxed) != Active) {
        S.StartupModalChanged.store(true, std::memory_order_relaxed);
    }
}

bool IsStartupModalActive() {
    return Detail::GetOverlayState().StartupModalOpen.load(std::memory_order_relaxed);
}

bool ConsumeStartupModalChanged() {
    return Detail::GetOverlayState().StartupModalChanged.exchange(false, std::memory_order_relaxed);
}

void SetGameDisplayTitle(const char* Title) {
    auto& S = Detail::GetOverlayState();
    std::lock_guard Lock(S.ExtensionsMutex);
    S.GameDisplayTitle = (Title && *Title) ? Title : "Splatoon";
}

} // namespace SplatPortEngine::Renderer::Ui
