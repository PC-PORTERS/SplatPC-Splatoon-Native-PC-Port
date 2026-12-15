#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Ui/SubSettingRegistry.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

static bool DrawNavItem(OverlayState& S, const char* Id, std::string_view Label, bool Active, float Width,
                        const char* Badge = nullptr) {
    const float Scale = std::max(0.5f, ImGui::GetIO().FontGlobalScale);
    const float H = ImGui::GetFrameHeight() + 4.0f * Scale;
    const ImVec2 P0 = ImGui::GetCursorScreenPos();
    const ImVec2 P1(P0.x + Width, P0.y + H);
    const bool Clicked = ImGui::InvisibleButton(Id, ImVec2(Width, H), ImGuiButtonFlags_EnableNav);
    const bool Hovered = ImGui::IsItemHovered();
    const bool Focused = ImGui::IsItemFocused();

    const ImGuiID Key = ImGui::GetID(Id);
    const float Dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    float& Ht = S.NavHover[Key];
    const float Goal = (Active || Hovered || Focused) ? 1.0f : 0.0f;
    Ht += (Goal - Ht) * std::min(1.0f, Dt * 14.0f);

    const ImVec4 BtnCol = ImGui::GetStyleColorVec4(ImGuiCol_Button);
    const ImVec4 AccentCol = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
    const ImVec4 TextCol = ImGui::GetStyleColorVec4(ImGuiCol_Text);

    ImDrawList* Dl = ImGui::GetWindowDrawList();
    if (Active || Ht > 0.02f) {
        const float BgAlpha = Active ? 0.55f : 0.35f * Ht;
        Dl->AddRectFilled(P0, P1, ImGui::GetColorU32(ImVec4(BtnCol.x, BtnCol.y, BtnCol.z, BgAlpha)), 3.0f * Scale);
    }
    if (Active || Ht > 0.05f) {
        const float BarH = H * (Active ? 0.62f : 0.42f * Ht);
        const float By0 = P0.y + (H - BarH) * 0.5f;
        const float BarAlpha = Active ? 1.0f : 0.78f * Ht;
        Dl->AddRectFilled(ImVec2(P0.x + 2.0f * Scale, By0), ImVec2(P0.x + 5.0f * Scale, By0 + BarH),
                          ImGui::GetColorU32(ImVec4(AccentCol.x, AccentCol.y, AccentCol.z, BarAlpha)), 1.5f * Scale);
    }
    if (Focused) {
        Dl->AddRect(P0, P1, ImGui::GetColorU32(ImVec4(AccentCol.x, AccentCol.y, AccentCol.z, 0.90f)), 3.0f * Scale,
                    0, 1.5f * Scale);
    }

    const char* LabelBegin = Label.empty() ? "" : Label.data();
    const char* LabelEnd = Label.empty() ? nullptr : (Label.data() + Label.size());
    const ImVec2 Tsz = ImGui::CalcTextSize(LabelBegin, LabelEnd);
    const float Ty = P0.y + (H - Tsz.y) * 0.5f;
    const float TextAlpha = (Active || Hovered) ? 1.0f : 0.80f;
    Dl->AddText(ImVec2(P0.x + 12.0f * Scale, Ty),
                ImGui::GetColorU32(ImVec4(TextCol.x, TextCol.y, TextCol.z, TextAlpha)), LabelBegin, LabelEnd);

    if (Badge && *Badge) {
        const ImVec2 Bsz = ImGui::CalcTextSize(Badge);
        const float Bx = P1.x - Bsz.x - 8.0f * Scale;
        if (Bx > P0.x + 18.0f * Scale + Tsz.x) {
            Dl->AddText(ImVec2(Bx, Ty), ImGui::GetColorU32(ImVec4(AccentCol.x, AccentCol.y, AccentCol.z, 0.90f)),
                        Badge);
        }
    }
    return Clicked;
}

static void ClearDirectModPage(OverlayState& S) {
    S.DirectModPage = 0u;
    S.ModPageDirectOpen.store(false, std::memory_order_release);
    S.ModBackPressed.store(false, std::memory_order_release);
    S.FocusDirectCanvas = false;
}

ScopedPauseStyle::ScopedPauseStyle() {
    const float S = std::max(0.5f, ImGui::GetIO().FontGlobalScale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * S, 12.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * S, 5.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.0f * S, 4.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * S, 6.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(6.0f * S, 4.0f * S));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 4.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 2.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 3.0f * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 12.0f * S);
}

ScopedPauseStyle::~ScopedPauseStyle() {
    ImGui::PopStyleVar(16);
}

void ResetMenuSessionState(OverlayState& S) {
    S.PrevMenuOpen = false;
    ClearDirectModPage(S);
    S.MenuAnim = 0.0f;
    SetInputCaptureActive(false);
    GetSubSettingRegistry().NotifyMenuClosed();
}

void BuildSettingsMenuWindow(OverlayState& S) {
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const ImVec2 Center(Viewport->WorkPos.x + Viewport->WorkSize.x * 0.5f,
                        Viewport->WorkPos.y + Viewport->WorkSize.y * 0.5f);

    std::vector<ExtensionPage> Mods;
    std::string ReqTab, TogTab, GameTitle;
    {
        std::lock_guard Lock(S.ExtensionsMutex);
        Mods = S.ModPages;
        ReqTab.swap(S.RequestedTabTitle);
        TogTab.swap(S.ToggledTabTitle);
        GameTitle = S.GameDisplayTitle;
    }

    auto& Registry = GetSubSettingRegistry();
    Registry.EnsureBuiltInsRegistered();

    if (!ReqTab.empty()) {
        if (Registry.SelectByTitle(ReqTab)) {
            ClearDirectModPage(S);
            SetInputCaptureActive(false);
        }
    }
    if (!TogTab.empty()) {
        if (S.DirectModPage != 0u) {
            if (Registry.SelectByTitle(TogTab)) {
                ClearDirectModPage(S);
                SetInputCaptureActive(false);
            }
        } else {
            switch (Registry.ToggleByTitle(TogTab)) {
            case SubSettingRegistry::ToggleResult::ShouldCloseMenu: SetMenuOpen(false); break;
            case SubSettingRegistry::ToggleResult::Switched:
                ClearDirectModPage(S);
                SetInputCaptureActive(false);
                break;
            case SubSettingRegistry::ToggleResult::NotFound: break;
            }
        }
    }

    if (S.DirectModPage != 0u) {
        const bool StillExists =
            std::any_of(Mods.begin(), Mods.end(), [&](const ExtensionPage& P) { return P.Handle == S.DirectModPage; });
        if (StillExists) {
            DrawDirectModPageWindow(S, Mods);
            return;
        }
        ClearDirectModPage(S);
        Registry.SelectByTitle("Mods");
    }

    S.ModPageDirectOpen.store(false, std::memory_order_release);

    const float Dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    S.MenuAnim = std::min(1.0f, S.MenuAnim + Dt * 12.0f);
    const float Ease = 1.0f - (1.0f - S.MenuAnim) * (1.0f - S.MenuAnim);

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        Viewport->Pos, ImVec2(Viewport->Pos.x + Viewport->Size.x, Viewport->Pos.y + Viewport->Size.y),
        IM_COL32(0, 0, 0, int(135.0f * Ease)));

    ScopedPauseStyle PauseStyle;

    const float UiScale = std::max(0.5f, ImGui::GetIO().FontGlobalScale);
    const float MaxW = std::max(200.0f, Viewport->WorkSize.x - 24.0f);
    const float MaxH = std::max(200.0f, Viewport->WorkSize.y - 24.0f);
    const float WinW = std::clamp(Viewport->WorkSize.x * 0.80f, std::min(720.0f * UiScale, MaxW),
                                  std::min(1160.0f * UiScale, MaxW));
    const float WinH = std::clamp(Viewport->WorkSize.y * 0.82f, std::min(500.0f * UiScale, MaxH),
                                  std::min(760.0f * UiScale, MaxH));
    ImGui::SetNextWindowPos(Center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(WinW, WinH), ImGuiCond_Always);

    bool Open = true;
    constexpr ImGuiWindowFlags WinFlags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
                                          ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                          ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("###settings", &Open, WinFlags)) {
        ImGui::End();
        return;
    }

    const float AvailW = ImGui::GetContentRegionAvail().x;
    const float RailW = std::clamp(AvailW * 0.24f, 150.0f * UiScale, 230.0f * UiScale);

    bool ShouldClose = false;
    bool ShouldQuit = false;
    bool ChangedActive = false;

    Registry.WithLockedState([&](const std::vector<std::unique_ptr<SubSetting>>& Items, SubSettingRegistry& Reg) {
        SubSetting* Active = Reg.ActiveLocked();
        if (!Active || !Active->IsVisible()) {
            Reg.SelectFirstVisibleLocked();
            Active = Reg.ActiveLocked();
        }

        if (ImGui::BeginChild("##pause_nav", ImVec2(RailW, 0.0f), ImGuiChildFlags_Borders)) {
            ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", GameTitle.c_str());
            ImGui::Separator();
            ImGui::Spacing();

            const float BottomH =
                (ImGui::GetFrameHeight() + 4.0f * UiScale) * 2.0f + ImGui::GetStyle().ItemSpacing.y * 3.0f;
            if (ImGui::BeginChild("##nav_scroll", ImVec2(0.0f, -BottomH), 0)) {
                const float BtnW = ImGui::GetContentRegionAvail().x;
                for (const auto& Item : Items) {
                    if (!Item || !Item->IsVisible()) continue;
                    char IdBuf[48]{};
                    std::snprintf(IdBuf, sizeof(IdBuf), "##nav_sub_%llu",
                                  static_cast<unsigned long long>(Item->Handle()));
                    const bool IsActive = (Item.get() == Active);
                    if (DrawNavItem(S, IdBuf, Item->Title(), IsActive, BtnW, Item->StatusBadge())) {
                        if (Reg.ActivateLocked(Item.get())) {
                            Active = Reg.ActiveLocked();
                            ChangedActive = true;
                        }
                    }
                }
            }
            ImGui::EndChild();

            ImGui::Separator();
            const float BtnW = ImGui::GetContentRegionAvail().x;
            if (ImGui::Button("Resume", ImVec2(BtnW, 0.0f))) ShouldClose = true;
            if (ImGui::Button("Quit Game", ImVec2(BtnW, 0.0f))) ShouldQuit = true;
        }
        ImGui::EndChild();

        ImGui::SameLine();

        if (ImGui::BeginChild("##pause_content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
            Active = Reg.ActiveLocked();
            if (Active) {
                const std::string Header = Active->HeaderTitle();
                ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", Header.c_str());
                ImGui::Separator();
                ImGui::Spacing();

                switch (Active->Draw(SubSettingContext{&GetModUiAdapter()})) {
                case SubSettingAction::RequestQuit: ShouldQuit = true; break;
                case SubSettingAction::CloseMenu: ShouldClose = true; break;
                case SubSettingAction::Back:
                    if (Reg.SelectFirstVisibleLocked()) ChangedActive = true;
                    break;
                case SubSettingAction::Stay: break;
                }
            } else {
                ImGui::TextDisabled("No settings categories available.");
            }
        }
        ImGui::EndChild();
    });

    ImGui::End();
    if (ChangedActive) SetInputCaptureActive(false);
    if (ShouldQuit) OpenQuitConfirmation();
    if (!Open || ShouldClose) SetMenuOpen(false);
}

} // namespace Detail

} // namespace SplatPortEngine::Renderer::Ui
