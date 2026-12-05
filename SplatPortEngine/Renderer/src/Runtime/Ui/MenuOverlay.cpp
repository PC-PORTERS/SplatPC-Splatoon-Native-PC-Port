#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Ui/DisplaySettings.hpp"

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

const SplatModUi& GetModUiAdapter() {
    static const SplatModUi Adapter = {
        nullptr,
        [](void*, const char* Text) { ImGui::TextUnformatted(Text ? Text : ""); },
        [](void*, float R, float G, float B, float A, const char* Text) {
            ImGui::TextColored(ImVec4(R, G, B, A), "%s", Text ? Text : "");
        },
        [](void*, const char* Text) { ImGui::TextWrapped("%s", Text ? Text : ""); },
        [](void*) { ImGui::Separator(); },
        [](void*, const char* Label) { ImGui::SeparatorText(Label ? Label : ""); },
        [](void*) { ImGui::Spacing(); },
        [](void*) { ImGui::SameLine(); },
        [](void*, const char* Label, float Width) { return ImGui::Button(Label ? Label : "", ImVec2(Width, 0.0f)); },
        [](void*, const char* Label, bool* Val) { return Val ? ImGui::Checkbox(Label ? Label : "", Val) : false; },
        [](void*, const char* Label, int* Val, int MinV, int MaxV, const char* Fmt) {
            return Val ? ImGui::SliderInt(Label ? Label : "", Val, MinV, MaxV, (Fmt && *Fmt) ? Fmt : "%d") : false;
        },
        [](void*, const char* Label, const char* Hint, char* Buf, size_t Cap) {
            return (Buf && Cap > 0u) ? ImGui::InputTextWithHint(Label ? Label : "", Hint ? Hint : "", Buf, Cap) : false;
        },
        [](void*, bool Disabled) { ImGui::BeginDisabled(Disabled); },
        [](void*) { ImGui::EndDisabled(); },
        [](void*, const char* Text) { ImGui::SetClipboardText(Text ? Text : ""); },
    };
    return Adapter;
}

static void DrawDisplayPage(OverlayState& S) {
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

    ImGui::SeparatorText("Frame Rate & Sync");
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

    ImGui::SeparatorText("FPS Overlays");
    bool PerfVis = IsPerfOverlayVisible();
    if (ImGui::Checkbox("Performance overlay (F3)", &PerfVis)) SetPerfOverlayVisible(PerfVis);
    bool SimpleVis = IsSimpleOverlayVisible();
    if (ImGui::Checkbox("Simple FPS overlay", &SimpleVis)) SetSimpleOverlayVisible(SimpleVis);
    ImGui::Spacing();
    if (ImGui::Button("Back")) S.ActiveTab = -1;
}

void BuildSettingsMenuWindow(OverlayState& S) {
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const ImVec2 Center(Viewport->WorkPos.x + Viewport->WorkSize.x * 0.5f,
                        Viewport->WorkPos.y + Viewport->WorkSize.y * 0.5f);
    ImGui::SetNextWindowPos(Center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.0f, 640.0f), ImGuiCond_Always);

    std::vector<ExtensionPage> Tabs, Mods;
    std::string ReqTab, TogTab, GameTitle;
    {
        std::lock_guard Lock(S.ExtensionsMutex);
        Tabs = S.SettingsTabs;
        Mods = S.ModPages;
        ReqTab.swap(S.RequestedTabTitle);
        TogTab.swap(S.ToggledTabTitle);
        GameTitle = S.GameDisplayTitle;
    }

    if (!ReqTab.empty()) {
        for (size_t I = 0u; I < Tabs.size(); ++I) {
            if (Tabs[I].Title == ReqTab) {
                S.ActiveTab = static_cast<int>(I) + 1;
                S.ShowModsView = false;
                S.ActiveModPage = 0u;
                break;
            }
        }
    }
    if (!TogTab.empty()) {
        for (size_t I = 0u; I < Tabs.size(); ++I) {
            if (Tabs[I].Title == TogTab) {
                if (S.ActiveTab == static_cast<int>(I) + 1)
                    SetMenuOpen(false);
                else
                    S.ActiveTab = static_cast<int>(I) + 1;
                break;
            }
        }
    }

    bool Open = true;
    const std::string Title = GameTitle + " Settings###settings";
    if (!ImGui::Begin(Title.c_str(), &Open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize)) {
        ImGui::End();
        return;
    }

    if (S.ActiveModPage != 0u) {
        const ExtensionPage* Active = nullptr;
        for (const auto& P : Mods) {
            if (P.Handle == S.ActiveModPage) {
                Active = &P;
                break;
            }
        }
        if (!Active || !Active->Draw || Active->Draw(&GetModUiAdapter(), Active->User) == SPLATMOD_MENU_BACK) {
            S.ActiveModPage = 0u;
        } else {
            ImGui::Separator();
            if (ImGui::Button("Back", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) S.ActiveModPage = 0u;
        }
    } else if (S.ShowModsView) {
        ImGui::TextDisabled("Mod Menus (%zu):", Mods.size());
        ImGui::Separator();
        for (const auto& P : Mods) {
            if (ImGui::Button(P.Title.c_str())) S.ActiveModPage = P.Handle;
            if (P.Status) {
                if (const char* St = P.Status(P.User); St && *St) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", St);
                }
            }
        }
        ImGui::Spacing();
        if (ImGui::Button("Back")) S.ShowModsView = false;
    } else if (S.ActiveTab == 0) {
        DrawDisplayPage(S);
    } else if (S.ActiveTab > 0 && static_cast<size_t>(S.ActiveTab - 1) < Tabs.size()) {
        const auto& Tab = Tabs[static_cast<size_t>(S.ActiveTab - 1)];
        if (Tab.Draw && Tab.Draw(&GetModUiAdapter(), Tab.User) == SPLATMOD_MENU_BACK) S.ActiveTab = -1;
        ImGui::Spacing();
        if (ImGui::Button("Back")) S.ActiveTab = -1;
    } else {
        const float W = ImGui::GetContentRegionAvail().x;
        if (ImGui::Button("Display", ImVec2(W, 0.0f))) S.ActiveTab = 0;
        for (size_t I = 0u; I < Tabs.size(); ++I) {
            if (ImGui::Button(Tabs[I].Title.c_str(), ImVec2(W, 0.0f))) S.ActiveTab = static_cast<int>(I) + 1;
        }
        if (!Mods.empty() && ImGui::Button("Mods", ImVec2(W, 0.0f))) S.ShowModsView = true;
        ImGui::Separator();
        if (ImGui::Button("Quit Game", ImVec2(W, 0.0f))) OpenQuitConfirmation();
    }

    ImGui::End();
    if (S.ActiveTab != S.PrevActiveTab) {
        SetInputCaptureActive(false);
        S.PrevActiveTab = S.ActiveTab;
    }
    if (!Open) SetMenuOpen(false);
}

} // namespace Detail

} // namespace SplatPortEngine::Renderer::Ui
