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
    return Dirty;
}

static bool DrawFilteringAndScalingSection(DisplayConfig& Cfg) {
    bool Dirty = false;
    ImGui::SeparatorText("Texture Filtering & Scaling");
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

    static constexpr const char* AaLabels[] = {"Off", "FXAA", "SMAA"};
    int AaMode =
        std::clamp(Cfg.AaMode.load(std::memory_order_relaxed), 0, static_cast<int>(AntiAliasingMode::Count) - 1);
    if (ImGui::Combo("Anti-aliasing", &AaMode, AaLabels, static_cast<int>(AntiAliasingMode::Count))) {
        Cfg.AaMode.store(AaMode, std::memory_order_relaxed);
        Dirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Off: raw pixels. FXAA: fast smoothing. SMAA: crisp subpixel edge AA.");
    }

    static constexpr const char* UpscalerLabels[] = {"Off (Bilinear)", "FSR 1.0 (EASU + RCAS)", "Anime4K"};
    int Upscaler =
        std::clamp(Cfg.Upscaler.load(std::memory_order_relaxed), 0, static_cast<int>(UpscalerMode::Count) - 1);
    if (ImGui::Combo("Upscaler", &Upscaler, UpscalerLabels, static_cast<int>(UpscalerMode::Count))) {
        Cfg.Upscaler.store(Upscaler, std::memory_order_relaxed);
        Dirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Spatial upscaling from internal render resolution to your display.");
    }

    int Sharpness = std::clamp(Cfg.UpscalerSharpness.load(std::memory_order_relaxed), 0, 100);
    ImGui::BeginDisabled(Upscaler == static_cast<int>(UpscalerMode::Off));
    if (ImGui::SliderInt("Upscaler sharpness", &Sharpness, 0, 100, "%d %%")) {
        Cfg.UpscalerSharpness.store(Sharpness, std::memory_order_relaxed);
        Dirty = true;
    }
    ImGui::EndDisabled();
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
    Dirty |= DrawFrameRateSection(Cfg);
    Dirty |= DrawFilteringAndScalingSection(Cfg);
    Dirty |= DrawOverlaySection();
    if (Dirty) {
        if (const auto& Host = GetHostCallbacks(); Host.ConsumeGameSettingsSave) {
            Host.ConsumeGameSettingsSave(Host.User);
        }
    }
    return SubSettingAction::Stay;
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
