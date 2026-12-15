#include "Runtime/Ui/SubSettings/ModsSubSetting.hpp"
#include "HostBridge.hpp"
#include "ModRenderBridge.hpp"
#include "Runtime/Ui/ImGuiDetail.hpp"

#include <algorithm>
#include <type_traits>
#include <vector>

namespace SplatPortEngine::Renderer::Ui::Detail {

template <class Fn> static void InvokeWithOwner(const std::string& Owner, Fn&& Callback) {
    ModRenderBridge::InvokeInOwnerScope(
        Owner.c_str(), [](void* Ptr) { (*static_cast<std::remove_reference_t<Fn>*>(Ptr))(); }, &Callback);
}

static const ExtensionPage* FindModPage(const std::vector<ExtensionPage>& ModPages, SplatModHookHandle Handle) {
    for (const auto& P : ModPages) {
        if (P.Handle == Handle) return &P;
    }
    return nullptr;
}

std::string_view ModsSubSetting::Title() const {
    return "Mods";
}

std::string ModsSubSetting::HeaderTitle() const {
    if (EmbeddedModPage != 0u) {
        auto& S = GetOverlayState();
        std::lock_guard Lock(S.ExtensionsMutex);
        if (const ExtensionPage* Active = FindModPage(S.ModPages, EmbeddedModPage)) {
            return Active->Title;
        }
    }
    return std::string(Title());
}

int ModsSubSetting::SortOrder() const {
    return 1000;
}

void ModsSubSetting::ResetState() {
    EmbeddedModPage = 0u;
    ModToggleError.clear();
    ConfirmDeleteModId.clear();
}

void ModsSubSetting::OnDeactivate() {
    ResetState();
}

void ModsSubSetting::OnMenuClosed() {
    ResetState();
}

SubSettingAction ModsSubSetting::Draw(const SubSettingContext& Context) {
    auto& S = GetOverlayState();
    std::vector<ExtensionPage> ModPages;
    {
        std::lock_guard Lock(S.ExtensionsMutex);
        ModPages = S.ModPages;
    }

    if (EmbeddedModPage != 0u) {
        const ExtensionPage* Active = FindModPage(ModPages, EmbeddedModPage);
        if (!Active || !Active->Draw) {
            EmbeddedModPage = 0u;
        } else {
            const SplatModUi* Ui = Context.ModUi ? Context.ModUi : &GetModUiAdapter();
            int Result = SPLATMOD_MENU_STAY;
            InvokeWithOwner(Active->Owner, [&]() { Result = Active->Draw(Ui, Active->User); });
            if (Result == SPLATMOD_MENU_QUIT) {
                return SubSettingAction::RequestQuit;
            }
            if (Result == SPLATMOD_MENU_CLOSE) {
                EmbeddedModPage = 0u;
                S.ModBackPressed.store(false, std::memory_order_release);
                return SubSettingAction::CloseMenu;
            }
            if (Result == SPLATMOD_MENU_BACK) {
                EmbeddedModPage = 0u;
                S.ModBackPressed.store(false, std::memory_order_release);
                return SubSettingAction::Stay;
            }

            ImGui::Separator();
            if (ImGui::Button("Back", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {
                EmbeddedModPage = 0u;
            }
            return SubSettingAction::Stay;
        }
    }

    const auto& Host = GetHostCallbacks();
    if (Host.ConsumeModError) {
        std::string AsyncErr;
        Host.ConsumeModError(AsyncErr, Host.User);
        if (!AsyncErr.empty()) ModToggleError = std::move(AsyncErr);
    }
    std::vector<HostModEntry> LoadedMods;
    if (Host.ListMods) Host.ListMods(LoadedMods, Host.User);

    size_t EnabledCount = 0u;
    for (const auto& M : LoadedMods) {
        if (M.Enabled) ++EnabledCount;
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Mods (%zu/%zu enabled)", EnabledCount, LoadedMods.size());
    if (Host.RescanMods) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Rescan")) {
            ModToggleError.clear();
            ConfirmDeleteModId.clear();
            Host.RescanMods(Host.User);
            if (Host.ListMods) Host.ListMods(LoadedMods, Host.User);
        }
    }
    ImGui::Separator();

    if (LoadedMods.empty()) {
        ImGui::TextDisabled("No mods installed in mods/.");
    } else if (ImGui::BeginTable("##mods_table", 2,
                                 ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg |
                                     ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("mod", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("actions", ImGuiTableColumnFlags_WidthFixed);

        for (const auto& Mod : LoadedMods) {
            ImGui::TableNextRow();
            ImGui::PushID(Mod.Id.c_str());

            ImGui::TableSetColumnIndex(0);
            bool Enabled = Mod.Enabled;
            ImGui::BeginDisabled(!Host.SetModEnabled);
            if (ImGui::Checkbox("##enabled", &Enabled) && Host.SetModEnabled) {
                ModToggleError.clear();
                ConfirmDeleteModId.clear();
                std::string Err;
                if (!Host.SetModEnabled(Mod.Id.c_str(), Enabled, &Err, Host.User)) {
                    ModToggleError = Err.empty() ? (Mod.Name + ": toggle failed") : (Mod.Name + ": " + Err);
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginGroup();
            if (Mod.Enabled) {
                ImGui::TextWrapped("%s %s", Mod.Name.c_str(), Mod.Version.c_str());
            } else {
                ImGui::TextDisabled("%s %s (Disabled)", Mod.Name.c_str(), Mod.Version.c_str());
            }
            if (!Mod.Author.empty()) {
                ImGui::TextDisabled("by %s", Mod.Author.c_str());
            }
            ImGui::EndGroup();

            ImGui::TableSetColumnIndex(1);
            if (Host.DeleteMod) {
                if (ConfirmDeleteModId == Mod.Id) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.16f, 0.16f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.80f, 0.22f, 0.22f, 1.0f));
                    if (ImGui::SmallButton("Confirm Delete")) {
                        ModToggleError.clear();
                        std::string Err;
                        if (!Host.DeleteMod(Mod.Id.c_str(), &Err, Host.User)) {
                            ModToggleError = Err.empty() ? (Mod.Name + ": delete failed") : (Mod.Name + ": " + Err);
                        }
                        ConfirmDeleteModId.clear();
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Cancel")) ConfirmDeleteModId.clear();
                } else if (ImGui::SmallButton("Delete")) {
                    ConfirmDeleteModId = Mod.Id;
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (!ModToggleError.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", ModToggleError.c_str());
    }

    if (!ModPages.empty()) {
        ImGui::Spacing();
        ImGui::SeparatorText("Mod Menus");
        for (const auto& P : ModPages) {
            if (ImGui::Button(P.Title.c_str())) {
                EmbeddedModPage = P.Handle;
                S.ModPageDirectOpen.store(false, std::memory_order_release);
            }
            if (P.Status) {
                const char* St = nullptr;
                InvokeWithOwner(P.Owner, [&]() { St = P.Status(P.User); });
                if (St && *St) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", St);
                }
            }
        }
    }
    return SubSettingAction::Stay;
}

void DrawDirectModPageWindow(OverlayState& S, const std::vector<ExtensionPage>& ModPages) {
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const ImVec2 Center(Viewport->WorkPos.x + Viewport->WorkSize.x * 0.5f,
                        Viewport->WorkPos.y + Viewport->WorkSize.y * 0.5f);

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        Viewport->Pos, ImVec2(Viewport->Pos.x + Viewport->Size.x, Viewport->Pos.y + Viewport->Size.y),
        IM_COL32(6, 8, 16, 185));
    const float Scale = std::max(0.5f, ImGui::GetIO().FontGlobalScale);
    const ImVec2 WinSz(std::min(Viewport->WorkSize.x * 0.90f, 1120.0f * Scale),
                       std::min(Viewport->WorkSize.y * 0.88f, 700.0f * Scale));
    ImGui::SetNextWindowPos(Center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(WinSz, ImGuiCond_Always);
    if (S.FocusDirectCanvas) {
        ImGui::SetNextWindowFocus();
        S.FocusDirectCanvas = false;
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.13f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.66f, 0.94f, 0.12f, 0.90f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f * Scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f * Scale, 20.0f * Scale));
    if (ImGui::Begin("##mod_direct_canvas", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        const ExtensionPage* Active = FindModPage(ModPages, S.DirectModPage);
        if (!Active || !Active->Draw) {
            S.DirectModPage = 0u;
            S.ModPageDirectOpen.store(false, std::memory_order_release);
            S.ModBackPressed.store(false, std::memory_order_release);
            SetMenuOpen(false);
        } else {
            int Result = SPLATMOD_MENU_STAY;
            InvokeWithOwner(Active->Owner, [&]() { Result = Active->Draw(&GetModUiAdapter(), Active->User); });
            if (Result == SPLATMOD_MENU_QUIT) {
                OpenQuitConfirmation();
            } else if (Result == SPLATMOD_MENU_CLOSE || Result == SPLATMOD_MENU_BACK) {
                S.DirectModPage = 0u;
                S.ModPageDirectOpen.store(false, std::memory_order_release);
                S.ModBackPressed.store(false, std::memory_order_release);
                SetMenuOpen(false);
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
