#include "Online/Backends/SplatPcServer/SplatPcServerBackend.hpp"
#include "SplatModApi.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace ConfigUiDetail {

void DrawReadOnly(const SplatModUi* Ui, const char* Label, const std::string& Value) {
    const std::string Line = std::string(Label) + ": " + (Value.empty() ? "(automatic)" : Value);
    Ui->text(Ui->user, Line.c_str());
}

} // namespace ConfigUiDetail

void SplatPcServerBackend::WriteInputs() {
    Utils::CopyToBuffer(PseudoInput, sizeof(PseudoInput), Config.Pseudo);
    Utils::CopyToBuffer(ServerInput, sizeof(ServerInput), Config.Server);
}

void SplatPcServerBackend::ReadInputs() {
    Config.Pseudo = Utils::Trim(PseudoInput);
    Config.Server = Utils::Trim(ServerInput);
}

void SplatPcServerBackend::LoadConfig(const std::filesystem::path& SettingsPath) {
    LoadedSettingsPath = SettingsPath;
    Config = LoadServerConfig(SettingsPath);
    WriteInputs();
    RefreshProblems();
    StatusMessage.clear();
}

bool SplatPcServerBackend::SaveConfig(const std::filesystem::path& SettingsPath) {
    const std::filesystem::path Target = SettingsPath.empty() ? LoadedSettingsPath : SettingsPath;
    if (Target.empty()) return false;

    ReadInputs();
    RefreshProblems();

    const bool Saved = SaveServerConfig(Config, Target);
    if (!Saved) {
        StatusMessage = "Failed to save settings.ini.";
    } else if (!Problems.empty()) {
        StatusMessage = "Saved, but the backend will stay disabled: " + Problems.front();
    } else {
        StatusMessage = "Configuration saved. Restart the game to apply it.";
    }
    return Saved;
}

void SplatPcServerBackend::DrawStatus(const SplatModUi* Ui) const {
    if (!IsOnline()) {
        const std::string Reason = !BootError.empty() ? BootError : "Backend not active yet (restart after saving).";
        Ui->text_colored(Ui->user, 1.0f, 0.45f, 0.40f, 1.0f, Reason.c_str());
        return;
    }

    const ServerSession::Snapshot Snapshot = Session.GetSnapshot();
    switch (Snapshot.State) {
    case ServerSession::Phase::SignedIn:
        Ui->text_colored(Ui->user, 0.45f, 0.95f, 0.55f, 1.0f, Snapshot.Message.c_str());
        break;
    case ServerSession::Phase::Failed:
        Ui->text_colored(Ui->user, 1.0f, 0.45f, 0.40f, 1.0f, Snapshot.Message.c_str());
        break;
    default: Ui->text_colored(Ui->user, 1.0f, 0.82f, 0.35f, 1.0f, Snapshot.Message.c_str()); break;
    }
}

int SplatPcServerBackend::DrawConfigUi(const SplatModUi* Ui, bool StartupMode) {
    if (!Ui) return SPLATMOD_MENU_STAY;

    Ui->text_wrapped(Ui->user, "Sign-in and matchmaking through a SplatPC UDP router (no direct P2P). Changes "
                               "apply on the next launch.");
    Ui->spacing(Ui->user);
    DrawStatus(Ui);
    Ui->spacing(Ui->user);

    if (StartupMode) {
        Ui->input_text(Ui->user, "Pseudo", "2-10 characters", PseudoInput, sizeof(PseudoInput));
        Ui->input_text(Ui->user, "Server (IPv4:port)", "203.0.113.10:60000", ServerInput, sizeof(ServerInput));

        if (Ui->button(Ui->user, "Use community server defaults", 0.0f)) {
            Config.Server = std::string(ServerDefaults::Server);
            Config.Pseudo = Utils::Trim(PseudoInput);
            WriteInputs();
        }

        // Validate what is typed right now so a mistake is visible before saving.
        ReadInputs();
        RefreshProblems();
        for (const std::string& Problem : Problems)
            Ui->text_colored(Ui->user, 1.0f, 0.45f, 0.40f, 1.0f, Problem.c_str());
    } else {
        ConfigUiDetail::DrawReadOnly(Ui, "Pseudo", Config.Pseudo);
        ConfigUiDetail::DrawReadOnly(Ui, "Server", Config.Server);
        Ui->text_wrapped(Ui->user, "The account is configured at launch only (read-only during gameplay).");
    }

    if (!StatusMessage.empty()) {
        Ui->spacing(Ui->user);
        Ui->text_colored(Ui->user, 0.45f, 0.95f, 0.55f, 1.0f, StatusMessage.c_str());
    }
    return SPLATMOD_MENU_STAY;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
