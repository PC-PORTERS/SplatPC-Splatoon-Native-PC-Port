#include "Online/Backends/Offline/OfflineBackend.hpp"
#include "Online/OnlineSettings.hpp"
#include "SplatModApi.hpp"
#include "Utils.hpp"

#include <fstream>

namespace SplatPortEngine::Runtime::Online::Backends::Offline {

namespace OfflineDetail {

std::string SanitizePlayerName(std::string_view Raw) {
    std::string Out = Utils::Trim(Raw);
    if (Out.size() > 10u) Out.resize(10u);
    return Out.empty() ? std::string("default") : Out;
}

int OfflineSocketFail(uint32_t Err, uint32_t& OutGuestErr) {
    OutGuestErr = Err;
    return -1;
}

} // namespace OfflineDetail

BackendDescriptor OfflineBackend::Descriptor() {
    return {"offline", "Offline", "Disables all online services and network communication."};
}

OfflineBackend::OfflineBackend() {
    Utils::CopyToBuffer(PlayerNameInput, sizeof(PlayerNameInput), PlayerName);
}

BackendDescriptor OfflineBackend::Describe() const {
    return Descriptor();
}

bool OfflineBackend::IsOnline() const {
    return false;
}

void OfflineBackend::Boot(const std::filesystem::path&) {}

void OfflineBackend::Shutdown() {}

uint32_t OfflineBackend::GetPrincipalId() const {
    return 0u;
}

std::string OfflineBackend::GetAccountId() const {
    return {};
}

std::string OfflineBackend::GetMiiNameUtf8() const {
    return PlayerName;
}

bool OfflineBackend::AcquireNexToken(uint32_t, NexAuthToken& OutToken, std::string& OutError) {
    OutToken = {};
    OutError = "Online connection is disabled (Offline backend active).";
    return false;
}

void OfflineBackend::LoadConfig(const std::filesystem::path& SettingsPath) {
    LoadedSettingsPath = SettingsPath;
    std::string Resolved;
    if (const std::string EnvName = Utils::GetEnv({"SPLATPORT_PLAYER_NAME", "SPLATPORT_MII_NAME"}); !EnvName.empty()) {
        Resolved = EnvName;
    } else if (!SettingsPath.empty()) {
        std::ifstream In(SettingsPath, std::ios::binary);
        if (In) {
            const SettingMap Values = ParseSettingsStream(In);
            if (const auto It = Values.find("player_name"); It != Values.end()) Resolved = It->second;
        }
    }
    PlayerName = OfflineDetail::SanitizePlayerName(Resolved);
    Utils::CopyToBuffer(PlayerNameInput, sizeof(PlayerNameInput), PlayerName);
    StatusMessage.clear();
}

bool OfflineBackend::SaveConfig(const std::filesystem::path& SettingsPath) {
    const std::filesystem::path TargetPath = SettingsPath.empty() ? LoadedSettingsPath : SettingsPath;
    if (TargetPath.empty()) return false;

    PlayerName = OfflineDetail::SanitizePlayerName(PlayerNameInput);
    Utils::CopyToBuffer(PlayerNameInput, sizeof(PlayerNameInput), PlayerName);

    const bool Saved = UpdateSettingsFile({{"player_name", PlayerName}}, TargetPath);
    StatusMessage = Saved ? "Offline configuration saved." : "Failed to save settings.ini.";
    return Saved;
}

int OfflineBackend::DrawConfigUi(const SplatModUi* Ui, bool StartupMode) {
    if (!Ui) return SPLATMOD_MENU_STAY;

    Ui->text_wrapped(Ui->user, "Online services and sockets are disabled in Offline mode.");
    Ui->spacing(Ui->user);

    if (StartupMode) {
        if (Ui->input_text(Ui->user, "Player Name (Mii)", "default (max 10 chars)", PlayerNameInput,
                           sizeof(PlayerNameInput))) {
            PlayerName = OfflineDetail::SanitizePlayerName(PlayerNameInput);
            StatusMessage.clear();
        }
    } else {
        const std::string Line = "Player Name (Mii): " + PlayerName;
        Ui->text(Ui->user, Line.c_str());
        Ui->text_wrapped(Ui->user, "Username is configured at launch only (read-only during gameplay).");
    }

    if (!StatusMessage.empty()) {
        Ui->spacing(Ui->user);
        Ui->text_colored(Ui->user, 0.45f, 0.95f, 0.55f, 1.0f, StatusMessage.c_str());
    }
    return SPLATMOD_MENU_STAY;
}

int OfflineBackend::Socket(int, int, int, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::Blocked, OutGuestErr);
}

int OfflineBackend::Close(uint32_t, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

int OfflineBackend::Bind(uint32_t, const SocketEndpoint&, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

int OfflineBackend::Connect(uint32_t, const SocketEndpoint&, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::Blocked, OutGuestErr);
}

int OfflineBackend::ShutdownSocket(uint32_t, int, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

int OfflineBackend::GetSockName(uint32_t, SocketEndpoint&, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

int OfflineBackend::SetSockOpt(uint32_t, int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

int OfflineBackend::Select(int Nfds, uint32_t& ReadBits, uint32_t& WriteBits, uint32_t& ExceptBits, int64_t,
                           uint32_t& OutGuestErr) {
    if (Nfds < 0 || Nfds > 32) return OfflineDetail::OfflineSocketFail(SocketErr::Invalid, OutGuestErr);
    const uint32_t Mask = (Nfds == 32) ? ~0u : ((1u << Nfds) - 1u);
    if ((ReadBits | WriteBits | ExceptBits) & Mask) {
        return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
    }
    ReadBits = WriteBits = ExceptBits = 0u;
    OutGuestErr = SocketErr::Ok;
    return 0;
}

int OfflineBackend::Send(uint32_t, const uint8_t*, size_t, uint32_t, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

int OfflineBackend::Recv(uint32_t, uint8_t*, size_t, uint32_t, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

int OfflineBackend::SendTo(uint32_t, const uint8_t*, size_t, uint32_t, const SocketEndpoint&, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::Blocked, OutGuestErr);
}

int OfflineBackend::RecvFrom(uint32_t, uint8_t*, size_t, uint32_t, SocketEndpoint*, uint32_t& OutGuestErr) {
    return OfflineDetail::OfflineSocketFail(SocketErr::BadFd, OutGuestErr);
}

bool OfflineBackend::AllowPeer(uint32_t) {
    return false;
}

std::optional<uint32_t> OfflineBackend::ResolveHost(const std::string&) const {
    return std::nullopt;
}

uint32_t OfflineBackend::AssignedAddress() const {
    return 0u;
}

uint32_t OfflineBackend::AssignedSubnet() const {
    return 0u;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::Offline
