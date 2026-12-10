#include "Core/SubSettings/OnlineAccountSubSetting.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"

#include <memory>
#include <string>

namespace SplatPortEngine::Runtime::Detail {

namespace OnlineUiDetail {

struct StartupSelectionState {
    bool Initialized{false};
    std::string SelectedId;
    std::unique_ptr<Online::Backends::OnlineBackend> PendingConfig;
};

StartupSelectionState& StartupState() {
    static StartupSelectionState State;
    return State;
}

Online::Backends::OnlineBackend& ResolveStartupTarget(StartupSelectionState& State) {
    const std::string ActiveId = Online::OnlineManager::ActiveBackendId();
    if (State.SelectedId.empty() || State.SelectedId == ActiveId) {
        State.SelectedId = ActiveId;
        State.PendingConfig.reset();
        return Online::OnlineManager::ActiveBackend();
    }
    if (!State.PendingConfig || State.PendingConfig->Describe().Id != State.SelectedId) {
        State.PendingConfig = Online::OnlineBackendRegistry::Instance().Create(State.SelectedId);
        if (!State.PendingConfig) {
            State.SelectedId = ActiveId;
            return Online::OnlineManager::ActiveBackend();
        }
        State.PendingConfig->LoadConfig(Online::OnlineManager::ActiveSettingsPath());
    }
    return *State.PendingConfig;
}

} // namespace OnlineUiDetail

int DrawOnlineStartupModal(const SplatModUi* Ui, void*) {
    if (!Ui) return SPLATMOD_MENU_STAY;

    auto& Registry = Online::OnlineBackendRegistry::Instance();
    Registry.EnsureBuiltInsRegistered();
    const auto Backends = Registry.List();

    auto& State = OnlineUiDetail::StartupState();
    const std::string ActiveId = Online::OnlineManager::ActiveBackendId();
    if (!State.Initialized) {
        State.SelectedId = ActiveId;
        State.PendingConfig.reset();
        State.Initialized = true;
    }

    Ui->text_wrapped(Ui->user, "Choose the online backend for launch and adjust its configuration.");
    Ui->separator_text(Ui->user, "Backend Selection");

    for (const auto& Info : Backends) {
        const bool IsSelected = (Info.Id == State.SelectedId);
        const std::string Title(Info.DisplayName);
        const std::string Desc(Info.Description);
        const char* Badge = IsSelected ? (Info.Id == ActiveId ? "ACTIVE" : "SELECTED") : "";

        bool Clicked = false;
        if (Ui->ex && Ui->ex->option_card && Ui->ex->get_avail_size) {
            float AvailW = 0.0f;
            float AvailH = 0.0f;
            Ui->ex->get_avail_size(Ui->user, &AvailW, &AvailH);
            const float CardW = AvailW > 80.0f ? AvailW : 420.0f;
            const std::string CardId = "##startup_backend_" + std::string(Info.Id);
            Clicked = Ui->ex->option_card(Ui->user, CardId.c_str(), Title.c_str(), Desc.c_str(), Badge, IsSelected,
                                          CardW, 66.0f, 0.25f, 0.72f, 0.96f);
        } else {
            const std::string Label = Title + (Badge[0] ? std::string(" [") + Badge + "]" : "");
            Clicked = Ui->button(Ui->user, Label.c_str(), 0.0f);
        }
        if (Clicked) State.SelectedId = std::string(Info.Id);
    }

    if (State.SelectedId != ActiveId) {
        Ui->spacing(Ui->user);
        Ui->text_colored(Ui->user, 1.0f, 0.82f, 0.35f, 1.0f,
                         "Backend selection saved for next launch (restart required to apply).");
    }

    bool PromptOnLaunch = Online::OnlineManager::PromptOnLaunch();
    Ui->spacing(Ui->user);
    if (Ui->checkbox(Ui->user, "Show this selection popup at launch", &PromptOnLaunch)) {
        Online::OnlineManager::SetPromptOnLaunch(PromptOnLaunch);
    }

    Ui->separator_text(Ui->user, "Backend Configuration");
    auto& Target = OnlineUiDetail::ResolveStartupTarget(State);
    const int BackendRc = Target.DrawConfigUi(Ui, true);

    Ui->separator(Ui->user);
    if (Ui->button(Ui->user, "Save & Continue", 0.0f)) {
        Online::OnlineManager::SaveStartupSelection(State.SelectedId, Target, PromptOnLaunch);
        State.PendingConfig.reset();
        State.Initialized = false;
        return SPLATMOD_MENU_BACK;
    }
    if (BackendRc != SPLATMOD_MENU_STAY) {
        State.PendingConfig.reset();
        State.Initialized = false;
        return BackendRc;
    }
    return SPLATMOD_MENU_STAY;
}

std::string_view OnlineAccountSubSetting::Title() const {
    return "Online Account";
}

int OnlineAccountSubSetting::SortOrder() const {
    return 400;
}

Renderer::Ui::SubSettingAction OnlineAccountSubSetting::Draw(const Renderer::Ui::SubSettingContext& Context) {
    const SplatModUi* Ui = Context.ModUi;
    if (!Ui) return Renderer::Ui::SubSettingAction::Stay;

    auto& Backend = Online::OnlineManager::ActiveBackend();
    const auto Desc = Backend.Describe();
    const std::string ActiveLine = "Active backend: " + std::string(Desc.DisplayName);

    Ui->text(Ui->user, ActiveLine.c_str());
    if (!Desc.Description.empty()) {
        const std::string DescStr(Desc.Description);
        Ui->text_wrapped(Ui->user, DescStr.c_str());
    }
    Ui->spacing(Ui->user);

    bool PromptOnLaunch = Online::OnlineManager::PromptOnLaunch();
    if (Ui->checkbox(Ui->user, "Show backend selection popup on next launch", &PromptOnLaunch)) {
        Online::OnlineManager::SetPromptOnLaunch(PromptOnLaunch);
    }

    Ui->separator_text(Ui->user, "Backend Configuration");
    const int Rc = Backend.DrawConfigUi(Ui, false);
    return Renderer::Ui::SubSettingActionFromModResult(Rc);
}

} // namespace SplatPortEngine::Runtime::Detail
