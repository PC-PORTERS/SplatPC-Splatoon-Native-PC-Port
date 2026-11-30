#include "Online/OnlineBootDetail.hpp"
#include "Online/OnlineLogin.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <cstdio>
#include <ctime>

namespace SplatPortEngine::Runtime::Online {

bool FetchAccountNexToken(const std::string& AccountUrl, uint32_t GameServerId, uint32_t Pid,
                          const std::string& Password, NexToken& Out, std::string& ErrorOut) {
    const auto Transport = MakeHttpTransport(AccountUrl, BootDetail::HttpTimeoutMs);
    if (!Transport) {
        ErrorOut = "cannot initialize HTTP transport";
        return false;
    }
    char Path[96];
    std::snprintf(Path, sizeof(Path), "/v1/api/provider/nex_token/@me?game_server_id=%08X", GameServerId);
    const nlohmann::json Body = {{"pid", Pid}, {"password", Password}};
    const HttpReply R = Transport->Request("POST", Path, &Body);
    if (R.Status != 200 || !R.Body.is_object()) {
        ErrorOut = R.Status ? "server refused (" + std::to_string(R.Status) + ")" : "server unreachable";
        return false;
    }
    try {
        Out.Host = R.Body.at("host").get<std::string>();
        Out.Port = R.Body.at("port").get<uint16_t>();
        Out.NexPassword = R.Body.at("nex_password").get<std::string>();
        Out.Token = R.Body.at("token").get<std::string>();
        if (R.Body.at("pid").get<uint32_t>() != Pid) throw std::runtime_error("pid mismatch");
    } catch (const std::exception& E) {
        ErrorOut = std::string("bad answer: ") + E.what();
        return false;
    }
    return true;
}

bool NeedsStartupLogin() {
    if (IsSessionOffline() || GetOnlineConfig().Account) return false;
    if (ResolveSetting("SPLATPORT_ONLINE_SERVER", "online_server", "").empty()) return false;
    std::lock_guard Lock(BootDetail::StateMutex());
    return !BootDetail::Status().LoggedIn;
}

LoginFormValues CurrentLoginForm() {
    LoginFormValues Form;
    Form.Pseudo = ResolveSetting("SPLATPORT_PSEUDO", "pseudo", "");
    if (Form.Pseudo.empty()) Form.Pseudo = ResolveSetting("SPLATPORT_PLAYER_NAME", "player_name", "");
    if (Form.Pseudo == "default") Form.Pseudo.clear();
    Form.Server = ResolveSetting("SPLATPORT_ONLINE_SERVER", "online_server", std::string(PublicServer));

    OnlineConfig Cfg;
    Cfg.Online = ParseServerAddress(Form.Server, Cfg.Host, Cfg.Port);
    Form.RegisterUrl = ResolveRegisterUrl(Cfg);
    if (Form.RegisterUrl.empty()) Form.RegisterUrl = std::string(PublicRegister);
    Form.Nncs1 = ResolveSetting("SPLATPORT_ONLINE_NNCS1", "online_nncs1", "");
    Form.Nncs2 = ResolveSetting("SPLATPORT_ONLINE_NNCS2", "online_nncs2", "");
    if (Form.Nncs1.empty() || Form.Nncs2.empty()) {
        if (Cfg.Host == "173.249.46.125" || Form.Server == PublicServer) {
            if (Form.Nncs1.empty()) Form.Nncs1 = std::string(PublicNncs1);
            if (Form.Nncs2.empty()) Form.Nncs2 = std::string(PublicNncs2);
        } else if (Cfg.Host == "127.0.0.1") {
            if (Form.Nncs1.empty()) Form.Nncs1 = "127.0.0.1";
            if (Form.Nncs2.empty()) Form.Nncs2 = "127.0.0.2";
        } else if (!Cfg.Host.empty()) {
            if (Form.Nncs1.empty()) Form.Nncs1 = Cfg.Host;
            if (Form.Nncs2.empty()) Form.Nncs2 = Cfg.Host;
        }
    }
    return Form;
}

LoginStatus GetLoginStatus() {
    std::lock_guard Lock(BootDetail::StateMutex());
    const auto GameDir = SettingsFilePath().parent_path();
    BootDetail::RefreshStatusFilesLocked(GameDir, ResolveRegisterUrl(GetOnlineConfig()));
    return BootDetail::Status();
}

void StartInteractiveLogin(const LoginFormValues& RawForm) {
    if (BootDetail::LoginThread().joinable()) BootDetail::LoginThread().join();
    LoginFormValues Form{Utils::Trim(RawForm.Pseudo), Utils::Trim(RawForm.Server), Utils::Trim(RawForm.RegisterUrl),
                         Utils::Trim(RawForm.Nncs1), Utils::Trim(RawForm.Nncs2)};
    {
        std::lock_guard Lock(BootDetail::StateMutex());
        if (BootDetail::Status().Connecting) return;
        BootDetail::Status().Connecting = true;
        BootDetail::Status().HasError = false;
        BootDetail::Status().Detail.clear();
        BootDetail::Status().Message = "Connecting to server...";
    }

    BootDetail::LoginThread() = std::thread([Form]() {
        auto Fail = [](const std::string& Msg, const std::string& Detail = "") {
            std::lock_guard Lock(BootDetail::StateMutex());
            BootDetail::Status().Connecting = false;
            BootDetail::Status().HasError = true;
            BootDetail::Status().Message = Msg;
            BootDetail::Status().Detail = Detail;
        };
        if (!IsValidPseudo(Form.Pseudo)) return Fail("Pseudo must be 2 to 10 characters.");
        std::string Host;
        uint16_t Port = 0;
        if (!ParseServerAddress(Form.Server, Host, Port)) return Fail("Server must be IPv4:port.");
        if (!Utils::IsValidUrl(Form.RegisterUrl)) return Fail("Register URL must use https://.");
        if ((!Form.Nncs1.empty() && !Utils::IsValidIpv4(Form.Nncs1)) ||
            (!Form.Nncs2.empty() && !Utils::IsValidIpv4(Form.Nncs2))) {
            return Fail("NNCS1 and NNCS2 must be valid IPv4 addresses.");
        }
        std::string BaseUrl, RegPath;
        if (!SplitUrl(Form.RegisterUrl, BaseUrl, RegPath)) return Fail("Invalid Register URL.");
        const auto Transport = MakeHttpTransport(BaseUrl, BootDetail::HttpTimeoutMs);
        if (!Transport) return Fail("Cannot initialize HTTP transport.");
        const auto SettingsPath = SettingsFilePath();
        const auto GameDir = SettingsPath.parent_path();
        SetSessionOffline(false);
        const auto& Id = GetLocalIdentity();
        if (!IsValidIdentity(Id)) return Fail("Could not create online_identity.ini.");
        const Attestation Proof = BootDetail::ReadInstallProof(GameDir);
        std::string Token, Err, Detail;
        if (!PerformAccountLogin(*Transport, Form.RegisterUrl, RegPath, GameDir, Id.Pid, Id.Password, Form.Pseudo,
                                 Proof.Version, BootDetail::BuildClientProof(Proof), Token, Err, Detail)) {
            return Fail(Err, Detail);
        }
        SettingMap Updates{{"online_server", Form.Server},
                           {"online_register", Form.RegisterUrl},
                           {"pseudo", Form.Pseudo},
                           {"player_name", Form.Pseudo}};
        if (!Form.Nncs1.empty()) Updates["online_nncs1"] = Form.Nncs1;
        if (!Form.Nncs2.empty()) Updates["online_nncs2"] = Form.Nncs2;
        UpdateSettingsFile(Updates, SettingsPath);
        NotifyOnlineConfigChanged();
        SaveSessionToken(
            SessionToken{Token, Form.Server, Form.RegisterUrl, Id.Pid, Form.Pseudo, int64_t(std::time(nullptr))},
            GameDir / "online_session.ini");
        for (const auto& Problem : BootDetail::RefreshBossFiles(GameDir))
            Utils::TraceLog(Utils::LogLevel::Warning, "boss", "%s", Problem.c_str());
        const auto FriendsDir = GetFriendsDirectory();
        std::lock_guard Lock(BootDetail::StateMutex());
        BootDetail::Status().Connecting = false;
        BootDetail::Status().LoggedIn = true;
        BootDetail::Status().HasError = false;
        BootDetail::Status().Message = "Connected & session token saved!";
        BootDetail::Status().Detail.clear();
        BootDetail::RefreshStatusFilesLocked(GameDir, Form.RegisterUrl);
        if (!FriendsDir.empty())
            BootDetail::SpawnRelayLocked(Form.RegisterUrl, Form.Server, Form.Pseudo, GameDir, FriendsDir, Token, true);
    });
}

void ClearSavedTokens() {
    const auto GameDir = SettingsFilePath().parent_path();
    ClearSessionToken(GameDir / "online_session.ini");
    std::error_code Ec;
    std::filesystem::remove(GameDir / "online_registered.txt", Ec);
    std::lock_guard Lock(BootDetail::StateMutex());
    BootDetail::StopRelayLocked();
    BootDetail::Status().LoggedIn = false;
    BootDetail::Status().HasSavedToken = false;
    BootDetail::Status().HasRegistered = false;
    BootDetail::Status().HasError = false;
    BootDetail::Status().Message = "Saved tokens cleared.";
}

} // namespace SplatPortEngine::Runtime::Online
