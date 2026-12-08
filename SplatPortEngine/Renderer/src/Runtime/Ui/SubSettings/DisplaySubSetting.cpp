#include "Runtime/Ui/SubSettings/DisplaySubSetting.hpp"
#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Ui/DisplaySettings.hpp"

namespace SplatPortEngine::Renderer::Ui::Detail {

std::string_view DisplaySubSetting::Title() const {
    return "Display";
}

int DisplaySubSetting::SortOrder() const {
    return 0;
}

SubSettingAction DisplaySubSetting::Draw(const SubSettingContext&) {
    auto& S = GetOverlayState();
    auto& Cfg = GetDisplayConfig();

    ImGui::SeparatorText("Window");
    bool Fullscreen = S.FullscreenMirror.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Fullscreen", &Fullscreen)) {
        S.FullscreenValue.store(Fullscreen, std::memory_order_relaxed);
        S.FullscreenRequested.store(true, std::memory_order_relaxed);
        Cfg.Fullscreen.store(Fullscreen, std::memory_order_relaxed);
    }
    bool Borderless = S.BorderlessMirror.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Borderless window", &Borderless)) {
        S.BorderlessValue.store(Borderless, std::memory_order_relaxed);
        S.BorderlessRequested.store(true, std::memory_order_relaxed);
        Cfg.Borderless.store(Borderless, std::memory_order_relaxed);
    }
    bool ForceNativeAspect = Cfg.ForceNativeAspect.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("Lock 16:9 aspect ratio", &ForceNativeAspect)) {
        Cfg.ForceNativeAspect.store(ForceNativeAspect, std::memory_order_relaxed);
    }

    ImGui::SeparatorText("Frame Rate & Quality");
    bool Gsync = Cfg.Gsync.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("VRR / Immediate Present (G-Sync / FreeSync)", &Gsync)) Cfg.Gsync.store(Gsync);
    bool Fps120 = Cfg.Fps120.load(std::memory_order_relaxed);
    if (ImGui::Checkbox("120 FPS Interpolation", &Fps120)) {
        Cfg.Fps120.store(Fps120, std::memory_order_relaxed);
        if (!Fps120) Cfg.Fps180.store(false, std::memory_order_relaxed);
    }
    bool Fps180 = Cfg.Fps180.load(std::memory_order_relaxed);
    if (Fps120 && ImGui::Checkbox("180 FPS Interpolation (Experimental)", &Fps180)) {
        Cfg.Fps180.store(Fps180, std::memory_order_relaxed);
    }
    int Aniso = Cfg.MaxAnisotropy.load(std::memory_order_relaxed);
    if (ImGui::SliderInt("Anisotropic Filtering", &Aniso, 1, 16, "%dx")) {
        Cfg.MaxAnisotropy.store(Aniso, std::memory_order_relaxed);
    }

    ImGui::SeparatorText("FPS Overlays");
    bool PerfVis = IsPerfOverlayVisible();
    if (ImGui::Checkbox("Performance overlay (F3)", &PerfVis)) SetPerfOverlayVisible(PerfVis);
    bool SimpleVis = IsSimpleOverlayVisible();
    if (ImGui::Checkbox("Simple FPS overlay", &SimpleVis)) SetSimpleOverlayVisible(SimpleVis);

    return SubSettingAction::Stay;
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
