#pragma once

#include "Ui/ImGuiOverlay.hpp"

#include <SDL3/SDL_events.h>
#include <imgui.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Ui::Detail {

struct ExtensionPage {
    SplatModHookHandle Handle{0};
    std::string Title;
    SplatModMenuPageCallback Draw{nullptr};
    SplatModMenuStatusCallback Status{nullptr};
    void* User{nullptr};
};

struct OverlayState {
    bool Ready{false};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    std::vector<float> FrameHistory;
    float MaxFps{0.0f};
    std::chrono::steady_clock::time_point LastPresentTime{};
    bool HasLastPresent{false};

    uint64_t ShaderCompiles{0};
    uint64_t ShaderHits{0};
    double ShaderLastChange{-1.0e9};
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
    std::vector<ExtensionPage> SettingsTabs;
    SplatModMenuPageCallback StartupModalDraw{nullptr};
    void* StartupModalUser{nullptr};
    std::string GameDisplayTitle{"Splatoon"};

    std::string RequestedTabTitle;
    std::string ToggledTabTitle;
    bool PrevMenuOpen{false};
    int ActiveTab{-1};
    int PrevActiveTab{-1};
    SplatModHookHandle ActiveModPage{0};
    bool ShowModsView{false};
};

OverlayState& GetOverlayState();
const SplatModUi& GetModUiAdapter();

void UpdateShaderActivity(OverlayState& S);
void RecordFrameInterval(OverlayState& S);
void BuildPerformanceAndDebugWindows(OverlayState& S, VkExtent2D Extent);
void BuildSimpleFpsOverlay(OverlayState& S);
void BuildSettingsMenuWindow(OverlayState& S);
void BuildQuitConfirmationPopup(OverlayState& S);
void BuildStartupModalWindow(OverlayState& S);

} // namespace SplatPortEngine::Renderer::Ui::Detail
