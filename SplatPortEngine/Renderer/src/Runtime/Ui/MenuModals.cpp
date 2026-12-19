#include "Runtime/Ui/ImGuiDetail.hpp"
#include "Runtime/Ui/SubSettings/CallbackSubSetting.hpp"
#include "Ui/SubSettingRegistry.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

void BuildQuitConfirmationPopup(OverlayState& S) {
    if (S.QuitConfirmRequested.exchange(false, std::memory_order_relaxed)) {
        ImGui::OpenPopup("Quit Game?###quit_confirm");
    }
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const float Scale = std::max(0.5f, ImGui::GetIO().FontGlobalScale);
    ImGui::SetNextWindowPos(Viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ScopedPauseStyle PauseStyle;
    if (ImGui::BeginPopupModal("Quit Game?###quit_confirm", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        S.QuitConfirmOpen.store(true, std::memory_order_relaxed);
        ImGui::Text("Are you sure you want to quit?");
        ImGui::Separator();
        if (ImGui::Button("Quit", ImVec2(120.0f * Scale, 0.0f))) {
            S.QuitRequested.store(true, std::memory_order_relaxed);
            S.QuitConfirmOpen.store(false, std::memory_order_relaxed);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        const bool Cancel = ImGui::Button("Cancel", ImVec2(120.0f * Scale, 0.0f)) ||
                            S.CancelQuitConfirm.exchange(false, std::memory_order_relaxed) ||
                            ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (Cancel) {
            S.QuitConfirmOpen.store(false, std::memory_order_relaxed);
            ImGui::CloseCurrentPopup();
            if (S.QuitOpenedFromGameplay.exchange(false, std::memory_order_relaxed)) SetMenuOpen(false);
        }
        ImGui::EndPopup();
    } else if (!S.QuitConfirmRequested.load(std::memory_order_relaxed)) {
        S.QuitConfirmOpen.store(false, std::memory_order_relaxed);
    }
}

void BuildStartupModalWindow(OverlayState& S) {
    SplatModMenuPageCallback Draw{nullptr};
    void* User{nullptr};
    {
        std::lock_guard Lock(S.ExtensionsMutex);
        Draw = S.StartupModalDraw;
        User = S.StartupModalUser;
    }
    if (!Draw) {
        if (S.StartupModalOpen.exchange(false, std::memory_order_relaxed)) {
            S.StartupModalChanged.store(true, std::memory_order_relaxed);
        }
        return;
    }
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const float Scale = std::max(0.5f, ImGui::GetIO().FontGlobalScale);
    const float ModalW = std::min(480.0f * Scale, std::max(200.0f, Viewport->WorkSize.x - 24.0f));
    ImGui::SetNextWindowPos(Viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(ModalW, 0.0f), ImGuiCond_Always);
    ScopedPauseStyle LoginStyle;
    if (ImGui::Begin("Account Login###startup_modal", nullptr,
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove)) {
        const int Rc = Draw(&GetModUiAdapter(), User);
        if (Rc != SPLATMOD_MENU_STAY) {
            if (S.StartupModalOpen.exchange(false, std::memory_order_relaxed)) {
                S.StartupModalChanged.store(true, std::memory_order_relaxed);
            }
        }
    }
    ImGui::End();
}

} // namespace Detail

SplatModHookHandle RegisterMenuPage(const char* Title, SplatModMenuPageCallback Draw, SplatModMenuStatusCallback Status,
                                    void* User, const char* Owner) {
    auto& S = Detail::GetOverlayState();
    const uint64_t Handle = S.NextHandle.fetch_add(1u, std::memory_order_relaxed);
    std::lock_guard Lock(S.ExtensionsMutex);
    S.ModPages.push_back({Handle, Title ? Title : "Mod", Draw, Status, User, Owner ? Owner : ""});
    return Handle;
}

bool UnregisterMenuPage(SplatModHookHandle Handle) {
    auto& S = Detail::GetOverlayState();
    std::lock_guard Lock(S.ExtensionsMutex);
    for (auto It = S.ModPages.begin(); It != S.ModPages.end(); ++It) {
        if (It->Handle == Handle) {
            S.ModPages.erase(It);
            return true;
        }
    }
    return false;
}

SplatModHookHandle RegisterSettingsTab(const char* Title, SplatModMenuPageCallback Draw,
                                       SplatModMenuStatusCallback Status, void* User) {
    return GetSubSettingRegistry().Register<Detail::CallbackSubSetting>(Title ? Title : "Settings", Draw, Status, User);
}

bool UnregisterSettingsTab(SplatModHookHandle Handle) {
    return GetSubSettingRegistry().Unregister(Handle);
}

void OpenSettingsTab(const char* Title) {
    auto& S = Detail::GetOverlayState();
    {
        std::lock_guard Lock(S.ExtensionsMutex);
        S.RequestedTabTitle = Title ? Title : "";
    }
    SetMenuOpen(true);
}

void ToggleSettingsTab(const char* Title) {
    auto& S = Detail::GetOverlayState();
    if (!IsMenuOpen()) {
        OpenSettingsTab(Title);
        return;
    }
    std::lock_guard Lock(S.ExtensionsMutex);
    S.ToggledTabTitle = Title ? Title : "";
}

void OpenModPage(SplatModHookHandle PageHandle) {
    if (PageHandle == 0u) return;
    Detail::GetOverlayState().RequestedModPage.store(PageHandle, std::memory_order_release);
    SetMenuOpen(true);
}

} // namespace SplatPortEngine::Renderer::Ui
