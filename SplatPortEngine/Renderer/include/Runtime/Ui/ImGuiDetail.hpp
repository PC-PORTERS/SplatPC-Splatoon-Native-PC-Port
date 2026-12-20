#pragma once

#include "Ui/ImGuiOverlay.hpp"

#include <SDL3/SDL_events.h>
#include <imgui.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Ui::Detail {

struct ExtensionPage {
    SplatModHookHandle Handle{0};
    std::string Title;
    SplatModMenuPageCallback Draw{nullptr};
    SplatModMenuStatusCallback Status{nullptr};
    void* User{nullptr};
    std::string Owner;
};

struct OverlayState {
    bool Ready{false};
    uint32_t Format{0};
    std::vector<float> FrameHistory;
    float MaxFps{0.0f};
    std::chrono::steady_clock::time_point LastPresentTime{};
    bool HasLastPresent{false};

    uint64_t ShaderCompiles{0};
    uint64_t ShaderHits{0};
    uint64_t PendingCompiles{0};
    uint64_t SkippedDraws{0};
    uint64_t SkippedDrawsPerFrame{0};
    double ShaderLastChange{-1.0e9};
    std::chrono::steady_clock::time_point LastCompileActiveTime{};
    bool HasCompileActivity{false};
    bool ShaderCompiling{false};

    std::mutex EventMutex;
    std::vector<SDL_Event> Events;

    std::atomic<bool> InputCaptureActive{false};
    std::mutex CaptureMutex;
    std::vector<SDL_Event> CapturedEvents;
    bool PrevTriggerHeld[2]{false, false};

    std::atomic<bool> MenuOpen{false};
    std::atomic<bool> MenuChanged{false};
    std::atomic<bool> BlockUntilReleased{false};
    std::atomic<bool> PerfVisible{false};
    std::atomic<bool> PerfChanged{false};
    std::atomic<bool> SimpleVisible{false};
    std::atomic<bool> SimpleChanged{false};

    std::atomic<bool> FullscreenRequested{false};
    std::atomic<bool> FullscreenValue{false};
    std::atomic<bool> BorderlessRequested{false};
    std::atomic<bool> BorderlessValue{false};
    std::atomic<bool> FullscreenMirror{false};
    std::atomic<bool> BorderlessMirror{false};
    std::atomic<bool> QuitRequested{false};
    std::atomic<bool> QuitConfirmRequested{false};
    std::atomic<bool> QuitConfirmOpen{false};
    std::atomic<bool> QuitOpenedFromGameplay{false};
    std::atomic<bool> CancelQuitConfirm{false};
    std::atomic<bool> StartupModalOpen{false};
    std::atomic<bool> StartupModalChanged{false};

    std::mutex ExtensionsMutex;
    std::atomic<uint64_t> NextHandle{1};
    std::vector<ExtensionPage> ModPages;
    SplatModMenuPageCallback StartupModalDraw{nullptr};
    void* StartupModalUser{nullptr};
    std::string GameDisplayTitle{"Splatoon"};

    std::string RequestedTabTitle;
    std::string ToggledTabTitle;
    std::atomic<SplatModHookHandle> RequestedModPage{0};
    bool PrevMenuOpen{false};
    bool PrevInteractive{false};
    std::atomic<bool> InputResetRequested{false};
    SplatModHookHandle DirectModPage{0};
    std::atomic<bool> ModPageDirectOpen{false};
    std::atomic<bool> ModBackPressed{false};
    bool FocusDirectCanvas{false};
    uint64_t TextureEpoch{1u};
    float MenuAnim{0.0f};
    std::unordered_map<ImGuiID, float> NavHover;
    uint32_t SdlWindowId{0u};
};

// Applies cohesive spacing, border sizes, and corner rounding for pause menus and modals.
struct ScopedPauseStyle {
    ScopedPauseStyle();
    ~ScopedPauseStyle();
    ScopedPauseStyle(const ScopedPauseStyle&) = delete;
    ScopedPauseStyle& operator=(const ScopedPauseStyle&) = delete;
};

OverlayState& GetOverlayState();
bool IsOverlayActionInputEvent(uint32_t Type);
const SplatModUi& GetModUiAdapter();

uint64_t CreateModRgbaTexture(const uint8_t* Rgba, uint32_t Width, uint32_t Height);
void DestroyModTexture(uint64_t TexId);
void ClearModTextures();

void UpdateShaderActivity(OverlayState& S);
bool ShouldShowCompileToast(const OverlayState& S);
void BuildCompileToastOverlay(const OverlayState& S, bool PerfOverlayVisible);
void RecordFrameInterval(OverlayState& S);
void BuildPerformanceAndDebugWindows(OverlayState& S, uint32_t Width, uint32_t Height);
void BuildSimpleFpsOverlay(OverlayState& S);
void ResetMenuSessionState(OverlayState& S);
void DrawDirectModPageWindow(OverlayState& S, const std::vector<ExtensionPage>& ModPages);
void BuildSettingsMenuWindow(OverlayState& S);
void BuildQuitConfirmationPopup(OverlayState& S);
void BuildStartupModalWindow(OverlayState& S);

} // namespace SplatPortEngine::Renderer::Ui::Detail
