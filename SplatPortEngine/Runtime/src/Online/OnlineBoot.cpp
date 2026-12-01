#include "Online/OnlineBootDetail.hpp"
#include "Online/FriendsRelay.hpp"
#include "Online/OnlineLogin.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <cstdio>
#include <ctime>
#include <fstream>

namespace SplatPortEngine::Runtime::Online {
namespace BootDetail {

std::mutex& StateMutex() {
    static std::mutex M;
    return M;
}
std::shared_ptr<RelayState>& ActiveRelay() {
    static std::shared_ptr<RelayState> R;
    return R;
}
std::thread& LoginThread() {
    static std::thread T;
    return T;
}
LoginStatus& Status() {
    static LoginStatus S;
    return S;
}

nlohmann::json BuildClientProof(const Attestation& Proof) {
#ifdef SPLATPORT_GAME_REVISION
    constexpr unsigned Rev = SPLATPORT_GAME_REVISION;
#else
    constexpr unsigned Rev = 288u;
#endif
    return {{"version", Proof.Version}, {"code", Proof.Code}, {"revision", Rev}};
}

static std::filesystem::path DefaultIntegrityRoot() {
#ifdef SPLATPORT_DEFAULT_INTEGRITY_ROOT
    const char* V = SPLATPORT_DEFAULT_INTEGRITY_ROOT;
    if (V && *V) return std::filesystem::path(std::u8string(V, V + std::char_traits<char>::length(V)));
#endif
    return {};
}

static std::string DefaultAppVersion() {
#ifdef SPLATPORT_APP_VERSION
    const char* V = SPLATPORT_APP_VERSION;
    if (V && *V) return V;
#endif
    return {};
}

Attestation ReadInstallProof(const std::filesystem::path& GameDir) {
    return AttestInstall(ResolveIntegrityRoot(GameDir, DefaultIntegrityRoot()), DefaultAppVersion());
}

std::vector<std::string> RefreshBossFiles(const std::filesystem::path& GameDir) {
    const std::string BossEnv = Utils::GetEnv("SPLATPORT_BOSS_DIR");
    const std::filesystem::path Dir = !BossEnv.empty() ? std::filesystem::path(BossEnv) : (GameDir / "boss");
    const std::string BossUrl = ResolveSetting("SPLATPORT_ONLINE_BOSS", "online_boss", "");
    if (!GetOnlineConfig().Online || BossUrl.rfind("https://", 0) != 0) return WriteBossFiles(Dir, UnixMicrosNow());
    std::string Base, Prefix;
    if (!SplitUrl(BossUrl, Base, Prefix)) return {"online_boss must be https://host/path"};
    while (!Prefix.empty() && Prefix.back() == '/') Prefix.pop_back();
    const auto Transport = MakeHttpTransport(Base, HttpTimeoutMs);
    if (!Transport) return {"cannot initialize HTTP transport"};
    std::vector<std::string> Problems;
    for (const auto& [Task, Name] :
         std::vector<std::pair<const char*, const char*>>{{"schdat2", "VSSetting.byaml"},
                                                          {"optdat2", "Festival.byaml"},
                                                          {"optdat2", "HapTexture.bfres"},
                                                          {"optdat2", "PanelTexture.bfres"}}) {
        const auto R = Transport->Request("GET", Prefix + "/" + Task + "/" + Name, nullptr);
        if (R.HttpStatus != 200 || R.Raw.empty()) {
            Problems.push_back(std::string("online_boss ") + Name + ": HTTP " + std::to_string(R.HttpStatus));
            continue;
        }
        std::error_code Ec;
        std::filesystem::create_directories(Dir / Task, Ec);
        const auto Out = Dir / Task / Name, Tmp = Dir / Task / (std::string(Name) + ".tmp");
        {
            std::ofstream F(Tmp, std::ios::binary | std::ios::trunc);
            F.write(R.Raw.data(), std::streamsize(R.Raw.size()));
        }
        std::filesystem::rename(Tmp, Out, Ec);
        if (Ec) {
            std::filesystem::remove(Tmp, Ec);
            Problems.push_back(std::string("cannot write ") + Name);
        }
    }
    return Problems;
}

bool MarkerMatches(const std::filesystem::path& GameDir, const std::string& RegisterUrl) {
    if (RegisterUrl.empty()) return false;
    std::ifstream In(GameDir / "online_registered.txt", std::ios::binary);
    std::string Line;
    return In && std::getline(In, Line) && Utils::Trim(Line) == Utils::Trim(RegisterUrl);
}

void RefreshStatusFilesLocked(const std::filesystem::path& GameDir, const std::string& RegisterUrl) {
    std::error_code Ec;
    Status().HasIdentity = std::filesystem::exists(GameDir / "online_identity.ini", Ec);
    Status().Pid = (Status().HasIdentity && IsValidIdentity(GetLocalIdentity())) ? GetLocalIdentity().Pid : 0;
    Status().HasRegistered = MarkerMatches(GameDir, RegisterUrl);
    Status().HasSavedToken = LoadSessionToken(GameDir / "online_session.ini").has_value();
}

void StopRelayLocked() {
    if (!ActiveRelay()) return;
    {
        std::lock_guard Lock(ActiveRelay()->Mutex);
        ActiveRelay()->Stop = true;
    }
    ActiveRelay()->Wake.notify_all();
    ActiveRelay().reset();
}

static void RelayThreadMain(std::shared_ptr<RelayState> State, std::string RegisterUrl, std::string Server,
                            std::string Pseudo, std::filesystem::path GameDir, std::filesystem::path FriendsDir,
                            std::string InitialToken, bool SkipRegister) {
    std::string BaseUrl, RegisterPath;
    if (!SplitUrl(RegisterUrl, BaseUrl, RegisterPath)) return;
    const auto Transport = MakeHttpTransport(BaseUrl, HttpTimeoutMs);
    if (!Transport) return;
    const Attestation Proof = ReadInstallProof(GameDir);
    const auto& Id = GetLocalIdentity();
    if (!SkipRegister && RegisterPath != "/") {
        std::string Err;
        while (!CheckServerVersion(*Transport, DeriveHealthPath(RegisterPath), Proof.Version, Err) ||
               !EnsureRegistered(*Transport, RegisterUrl, RegisterPath, GameDir, Id.Pid, Id.Password, Err)) {
            Utils::TraceLog(Utils::LogLevel::Warning, "online", "%s", Err.c_str());
            WriteLoginState(FriendsDir, Err);
            std::unique_lock Lock(State->Mutex);
            if (State->Wake.wait_for(Lock, RelayInterval, [State] { return State->Stop; })) return;
        }
    }
    FriendsRelay Relay(*Transport, Id.Pid, Id.Password, Pseudo, GameDir, FriendsDir, BuildClientProof(Proof));
    if (!InitialToken.empty()) Relay.SetInitialToken(InitialToken);
    Relay.SetTokenCallback([GameDir, Server, RegisterUrl, Pseudo, Pid = Id.Pid](const std::string& Tok) {
        SaveSessionToken(SessionToken{Tok, Server, RegisterUrl, Pid, Pseudo, int64_t(std::time(nullptr))},
                         GameDir / "online_session.ini");
    });
    if (InitialToken.empty()) Relay.ClaimPseudo();
    while (true) {
        Relay.Step();
        std::unique_lock Lock(State->Mutex);
        if (State->Wake.wait_for(Lock, RelayInterval, [State] { return State->Stop; })) return;
    }
}

void SpawnRelayLocked(const std::string& RegisterUrl, const std::string& Server, const std::string& Pseudo,
                      const std::filesystem::path& GameDir, const std::filesystem::path& FriendsDir,
                      const std::string& InitialToken, bool SkipRegister) {
    StopRelayLocked();
    auto State = std::make_shared<RelayState>();
    ActiveRelay() = State;
    std::thread(RelayThreadMain, std::move(State), RegisterUrl, Server, Pseudo, GameDir, FriendsDir, InitialToken,
                SkipRegister)
        .detach();
}

} // namespace BootDetail

void OnlineBoot() {
    const auto Cfg = GetOnlineConfig();
    if (!Cfg.Online) return;
    const auto GameDir = SettingsFilePath().parent_path();
    for (const auto& Problem : BootDetail::RefreshBossFiles(GameDir))
        Utils::TraceLog(Utils::LogLevel::Warning, "boss", "%s", Problem.c_str());
    const std::string Url = ResolveRegisterUrl(Cfg);
    if (Url.empty() || !Utils::IsValidUrl(Url)) return;
    const auto FriendsDir = GetFriendsDirectory();
    if (FriendsDir.empty()) return;
    const std::string Server = Cfg.Host + ":" + std::to_string(Cfg.Port);
    const std::string Pseudo = GetPseudo();
    std::lock_guard Lock(BootDetail::StateMutex());
    BootDetail::RefreshStatusFilesLocked(GameDir, Url);
    if (const std::string EnvSocial = Utils::GetEnv("SPLATPORT_SOCIAL_URL"); !EnvSocial.empty()) {
        BootDetail::Status().LoggedIn = true;
        BootDetail::Status().Message = "Connected";
        BootDetail::SpawnRelayLocked(Url, Server, Pseudo, GameDir, FriendsDir, "", false);
        return;
    }
    const auto Saved = LoadSessionToken(GameDir / "online_session.ini");
    if (Saved && IsValidPseudo(Pseudo) && BootDetail::MarkerMatches(GameDir, Url) &&
        Saved->Pid == GetLocalIdentity().Pid && Saved->Server == Server && Saved->RegisterUrl == Url &&
        Saved->Pseudo == Pseudo && Saved->SavedAt > 0 &&
        int64_t(std::time(nullptr)) - Saved->SavedAt <= BootDetail::MaxSavedTokenAgeSec) {
        BootDetail::Status().LoggedIn = true;
        BootDetail::Status().HasSavedToken = true;
        BootDetail::Status().Message = "Signed in with saved session token";
        BootDetail::SpawnRelayLocked(Url, Server, Pseudo, GameDir, FriendsDir, Saved->Token, true);
    }
}

void OnlineShutdown() {
    {
        std::lock_guard Lock(BootDetail::StateMutex());
        BootDetail::StopRelayLocked();
    }
    if (BootDetail::LoginThread().joinable()) BootDetail::LoginThread().join();
}

} // namespace SplatPortEngine::Runtime::Online
