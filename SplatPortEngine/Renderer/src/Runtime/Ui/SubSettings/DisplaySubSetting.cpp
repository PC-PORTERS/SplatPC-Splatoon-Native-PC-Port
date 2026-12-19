#include "Runtime/Ui/SubSettings/DisplaySubSetting.hpp"
#include "HostBridge.hpp"
#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Ui/DisplaySettings.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Ui::Detail {

static bool DrawWindowSection(OverlayState& S, DisplayConfig& Cfg) {
    bool Dirty = false;
    ImGui::SeparatorText("Window");
    bool Fullscreen = S.FullscreenMirror.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Fullscreen", &Fullscreen)) {
        S.FullscreenValue.store(Fullscreen, std::memory_order_relaxed);
        S.FullscreenRequested.store(true, std::memory_order_relaxed);
        Cfg.Fullscreen.store(Fullscreen, std::memory_order_relaxed);
        Dirty = true;
    }
    bool Borderless = S.BorderlessMirror.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Borderless window", &Borderless)) {
        S.BorderlessValue.store(Borderless, std::memory_order_relaxed);
        S.BorderlessRequested.store(true, std::memory_order_relaxed);
        Cfg.Borderless.store(Borderless, std::memory_order_relaxed);
        Dirty = true;
    }
    bool ForceNativeAspect = Cfg.ForceNativeAspect.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Lock 16:9 aspect ratio", &ForceNativeAspect)) {
        Cfg.ForceNativeAspect.store(ForceNativeAspect, std::memory_order_relaxed);
        Dirty = true;
    }
    return Dirty;
}

static bool DrawResolutionSection(DisplayConfig& Cfg) {
    bool Dirty = false;
    ImGui::SeparatorText("Resolution");
    static constexpr const char* ResLabels[] = {
        "720p (1280x720)", "1080p (1920x1080)", "1440p (2560x1440)",
        "4K (3840x2160)",  "8K (7680x4320)",    "Native (Monitor)",
    };
    int ResIdx = std::clamp(Cfg.ResolutionIndex.load(std::memory_order_relaxed), 0, 5);
    if (ImGui::Combo("Render resolution", &ResIdx, ResLabels, 6)) {
        Cfg.ResolutionIndex.store(ResIdx, std::memory_order_relaxed);
        Cfg.HasExplicitTargetSize.store(false, std::memory_order_relaxed);
        Dirty = true;
    }
    if (Cfg.HasExplicitTargetSize.load(std::memory_order_relaxed)) {
        ImGui::TextDisabled("Custom target_width/target_height active in settings.ini; selecting a preset clears it.");
    } else if (ResIdx != Cfg.ActiveResolutionIndex.load(std::memory_order_relaxed)) {
        ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f), "Restart the game to apply the new render resolution.");
    } else {
        ImGui::TextDisabled("Changes take effect after restart.");
    }
    return Dirty;
}

static bool DrawFrameRateSection(DisplayConfig& Cfg) {
    bool Dirty = false;
    ImGui::SeparatorText("Frame Rate & Quality");
    bool Gsync = Cfg.Gsync.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("VRR / Immediate Present (G-Sync / FreeSync)", &Gsync)) {
        Cfg.Gsync.store(Gsync, std::memory_order_relaxed);
        Dirty = true;
    }
    bool Fps120 = Cfg.Fps120.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("120 FPS Interpolation", &Fps120)) {
        Cfg.Fps120.store(Fps120, std::memory_order_relaxed);
        if (!Fps120) Cfg.Fps180.store(false, std::memory_order_relaxed);
        Dirty = true;
    }
    bool Fps180 = Cfg.Fps180.load(std::memory_order_relaxed);
    if (Fps120 && ImGui::Checkbox("180 FPS Interpolation (Experimental)", &Fps180)) {
        Cfg.Fps180.store(Fps180, std::memory_order_relaxed);
        Dirty = true;
    }
    bool AsyncCompile = Cfg.AsyncShaderCompile.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Async shader & pipeline compile", &AsyncCompile)) {
        Cfg.AsyncShaderCompile.store(AsyncCompile, std::memory_order_relaxed);
        Dirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Loads and compiles shaders/pipelines on background threads, skipping draws until ready "
                          "to eliminate stutters.");
    }
    return Dirty;
}

static bool DrawFilteringSection(DisplayConfig& Cfg) {
    bool Dirty = false;
    ImGui::SeparatorText("Texture Filtering");
    static constexpr const char* AnisoLabels[] = {"Auto (game)", "2x", "4x", "8x", "16x"};
    static constexpr int AnisoValues[] = {0, 2, 4, 8, 16};
    const int CurAf = SanitizeAnisotropy(Cfg.AnisotropicFiltering.load(std::memory_order_relaxed));
    int AnisoIdx = 0;
    for (int I = 0; I < 5; ++I) {
        if (AnisoValues[I] == CurAf) AnisoIdx = I;
    }
    if (ImGui::Combo("Anisotropic filtering", &AnisoIdx, AnisoLabels, 5)) {
        Cfg.AnisotropicFiltering.store(AnisoValues[AnisoIdx], std::memory_order_relaxed);
        Dirty = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Sharpens ground and ink textures viewed at steep angles.");
    return Dirty;
}

static bool DrawOverlaySection() {
    bool Dirty = false;
    ImGui::SeparatorText("FPS Overlays");
    bool PerfVis = IsPerfOverlayVisible();
    if (ImGui::Checkbox("Performance overlay (F3)", &PerfVis)) {
        SetPerfOverlayVisible(PerfVis);
        Dirty = true;
    }
    bool SimpleVis = IsSimpleOverlayVisible();
    if (ImGui::Checkbox("Simple FPS overlay", &SimpleVis)) {
        SetSimpleOverlayVisible(SimpleVis);
        Dirty = true;
    }
    return Dirty;
}

static bool DrawInterfaceSection(DisplayConfig& Cfg) {
    static bool EditingImGuiScale = false;
    static float PendingImGuiScale = 1.0f;
    ImGui::SeparatorText("Interface");
    if (!EditingImGuiScale) {
        PendingImGuiScale = std::clamp(Cfg.ImGuiScale.load(std::memory_order_relaxed), 0.5f, 3.0f);
    }
    ImGui::SliderFloat("ImGui size multiplier", &PendingImGuiScale, 0.5f, 3.0f, "%.2fx");
    EditingImGuiScale = ImGui::IsItemActive();
    bool Dirty = false;
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        Cfg.ImGuiScale.store(std::clamp(PendingImGuiScale, 0.5f, 3.0f), std::memory_order_relaxed);
        EditingImGuiScale = false;
        Dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset##imgui_scale")) {
        PendingImGuiScale = 1.0f;
        EditingImGuiScale = false;
        Cfg.ImGuiScale.store(1.0f, std::memory_order_relaxed);
        Dirty = true;
    }
    return Dirty;
}

std::string_view DisplaySubSetting::Title() const {
    return "Display";
}

int DisplaySubSetting::SortOrder() const {
    return 0;
}

SubSettingAction DisplaySubSetting::Draw(const SubSettingContext&) {
    auto& S = GetOverlayState();
    auto& Cfg = GetDisplayConfig();
    bool Dirty = false;
    Dirty |= DrawWindowSection(S, Cfg);
    Dirty |= DrawResolutionSection(Cfg);
    Dirty |= DrawFrameRateSection(Cfg);
    Dirty |= DrawFilteringSection(Cfg);
    Dirty |= DrawOverlaySection();
    Dirty |= DrawInterfaceSection(Cfg);
    if (Dirty) {
        if (const auto& Host = GetHostCallbacks(); Host.ConsumeGameSettingsSave) {
            Host.ConsumeGameSettingsSave(Host.User);
        }
    }
    return SubSettingAction::Stay;
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
