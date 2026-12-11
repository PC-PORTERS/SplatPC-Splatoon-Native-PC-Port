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
    Utils::CopyToBuffer(RegisterInput, sizeof(RegisterInput), Config.RegisterUrl);
    Utils::CopyToBuffer(RegisterTokenInput, sizeof(RegisterTokenInput), Config.RegisterToken);
    Utils::CopyToBuffer(Nncs1Input, sizeof(Nncs1Input), Config.Nncs1);
    Utils::CopyToBuffer(Nncs2Input, sizeof(Nncs2Input), Config.Nncs2);
}

void SplatPcServerBackend::ReadInputs() {
    Config.Pseudo = Utils::Trim(PseudoInput);
    Config.Server = Utils::Trim(ServerInput);
    Config.RegisterUrl = Utils::Trim(RegisterInput);
    Config.RegisterToken = Utils::Trim(RegisterTokenInput);
    Config.Nncs1 = Utils::Trim(Nncs1Input);
    Config.Nncs2 = Utils::Trim(Nncs2Input);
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

    Ui->text_wrapped(Ui->user, "Sign-in, matchmaking and friends through a SplatPC UDP router (no direct P2P). Changes "
                               "apply on the next launch.");
    Ui->spacing(Ui->user);
    DrawStatus(Ui);
    Ui->spacing(Ui->user);

    if (StartupMode) {
        Ui->input_text(Ui->user, "Pseudo", "2-10 characters", PseudoInput, sizeof(PseudoInput));
        Ui->input_text(Ui->user, "Server (IPv4:port)", "203.0.113.10:60000", ServerInput, sizeof(ServerInput));
        Ui->input_text(Ui->user, "Register URL (optional)", "https://example.org/register", RegisterInput,
                       sizeof(RegisterInput));
        Ui->input_text(Ui->user, "Register Token (optional)", "empty for open registration", RegisterTokenInput,
                       sizeof(RegisterTokenInput));
        Ui->input_text(Ui->user, "NNCS1 (optional)", "virtual router NAT check", Nncs1Input, sizeof(Nncs1Input));
        Ui->input_text(Ui->user, "NNCS2 (optional)", "virtual router NAT check", Nncs2Input, sizeof(Nncs2Input));

        if (Ui->button(Ui->user, "Use community server defaults", 0.0f)) {
            Config.Server = std::string(ServerDefaults::Server);
            Config.RegisterUrl = std::string(ServerDefaults::RegisterUrl);
            Config.Nncs1.clear();
            Config.Nncs2.clear();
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
        ConfigUiDetail::DrawReadOnly(Ui, "Register URL",
                                     Config.RegisterUrl.empty() ? "(disabled)" : Config.RegisterUrl);
        ConfigUiDetail::DrawReadOnly(Ui, "Register Token", Config.RegisterToken.empty() ? "(none)" : "(configured)");
        ConfigUiDetail::DrawReadOnly(Ui, "NNCS1", Config.Nncs1);
        ConfigUiDetail::DrawReadOnly(Ui, "NNCS2", Config.Nncs2);
        Ui->text_wrapped(Ui->user, "The account is configured at launch only (read-only during gameplay).");
    }

    if (!StatusMessage.empty()) {
        Ui->spacing(Ui->user);
        Ui->text_colored(Ui->user, 0.45f, 0.95f, 0.55f, 1.0f, StatusMessage.c_str());
    }
    return SPLATMOD_MENU_STAY;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
