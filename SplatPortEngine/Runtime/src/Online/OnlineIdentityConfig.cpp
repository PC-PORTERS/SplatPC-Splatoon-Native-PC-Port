#include "Online/OnlineIdentity.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <atomic>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>

namespace SplatPortEngine::Runtime::Online {

static std::atomic<bool>& OfflineFlag() {
    static std::atomic<bool> Flag{false};
    return Flag;
}
static std::atomic<unsigned>& ConfigGeneration() {
    static std::atomic<unsigned> Gen{0};
    return Gen;
}

void SetSessionOffline(bool Offline) {
    OfflineFlag().store(Offline, std::memory_order_relaxed);
}
bool IsSessionOffline() {
    return OfflineFlag().load(std::memory_order_relaxed);
}
void NotifyOnlineConfigChanged() {
    ConfigGeneration().fetch_add(1, std::memory_order_release);
}

std::string ResolveAccountUrl() {
    const std::string Url = ResolveSetting("RBREW_ONLINE_ACCOUNT", "online_account", "");
    return Url.rfind("https://", 0) == 0 ? Url : std::string();
}

static OnlineConfig ReadUncachedConfig() {
    OnlineConfig Cfg;
    if (Utils::GetEnvFlag("SPLATPORT_OFFLINE", false) || Utils::GetEnvFlag("RBREW_OFFLINE", false)) return Cfg;
    const std::string Server = ResolveSetting("RBREW_ONLINE_SERVER", "online_server", "");
    Cfg.Online = !Server.empty() && ParseServerAddress(Server, Cfg.Host, Cfg.Port);
    Cfg.AccountUrl = ResolveAccountUrl();
    Cfg.Account = Cfg.Online && !Cfg.AccountUrl.empty();
    if (Cfg.Online && !IsValidIdentity(GetLocalIdentity())) Cfg.Online = false;
    return Cfg;
}

OnlineConfig GetOnlineConfig() {
    if (IsSessionOffline()) return {};
    static std::mutex Mtx;
    static OnlineConfig Cached;
    static unsigned Seen = ~0u;
    const unsigned Gen = ConfigGeneration().load(std::memory_order_acquire);
    std::lock_guard Lock(Mtx);
    if (Seen != Gen) {
        Cached = ReadUncachedConfig();
        Seen = Gen;
    }
    return Cached;
}

const Identity& GetLocalIdentity() {
    static const Identity Id = [] {
        try {
            const auto Dir = SettingsFilePath().parent_path();
            if (!ResolveAccountUrl().empty())
                return LoadOrCreateIdentity(Dir / "account_identity.ini", AccountPidBase, AccountPidSpan);
            return LoadOrCreateIdentity(Dir / "online_identity.ini");
        } catch (const std::exception& E) {
            Utils::TraceLog(Utils::LogLevel::Warning, "online", "identity unavailable: %s", E.what());
            return Identity{};
        }
    }();
    return Id;
}

std::string GetPseudo() {
    return ResolveSetting("RBREW_PSEUDO", "pseudo", "");
}

std::string ResolveRegisterUrl(const OnlineConfig& Cfg) {
    if (const char* Env = std::getenv("RBREW_SOCIAL_URL"); Env && *Env) return Env;
    if (Cfg.Account) return {};
    const std::string Configured = ResolveSetting("RBREW_ONLINE_REGISTER", "online_register", "");
    if (!Configured.empty()) return Configured;
    if (!Cfg.Online) return {};
    const std::string Server = Cfg.Host + ":" + std::to_string(Cfg.Port);
    const std::filesystem::path ScriptsDir = SettingsFilePath().parent_path().parent_path() / "scripts";
    for (const char* Name : {"server.txt", "server.public.txt"}) {
        std::ifstream In(ScriptsDir / Name);
        if (!In) continue;
        const auto Kv = ParseSettingsStream(In);
        const auto Srv = Kv.find("server");
        const auto Reg = Kv.find("register");
        if (Srv != Kv.end() && Srv->second == Server && Reg != Kv.end() && !Reg->second.empty()) return Reg->second;
    }
    if (Server == PublicServer) return std::string(PublicRegister);
    return {};
}

std::string ResolveDnsOverride(const OnlineConfig& Cfg) {
    if (const char* Env = std::getenv("RBREW_DNS_OVERRIDE"); Env && *Env) return Env;
    if (!Cfg.Online) return {};
    std::string N1 = ResolveSetting("RBREW_ONLINE_NNCS1", "online_nncs1", "");
    std::string N2 = ResolveSetting("RBREW_ONLINE_NNCS2", "online_nncs2", "");
    if (N1.empty() || N2.empty()) {
        if (Cfg.Host == "173.249.46.125") {
            if (N1.empty()) N1 = std::string(PublicNncs1);
            if (N2.empty()) N2 = std::string(PublicNncs2);
        } else if (Cfg.Host == "127.0.0.1") {
            if (N1.empty()) N1 = "127.0.0.1";
            if (N2.empty()) N2 = "127.0.0.2";
        } else {
            if (N1.empty()) N1 = Cfg.Host;
            if (N2.empty()) N2 = Cfg.Host;
        }
    }
    return "nncs1.app.nintendowifi.net=" + N1 + ",nncs2.app.nintendowifi.net=" + N2;
}

std::filesystem::path GetFriendsDirectory() {
    if (const char* Env = std::getenv("RBREW_FRIENDS_DIR"); Env && *Env) return std::filesystem::path(Env);
    if (!GetOnlineConfig().Online) return {};
    return SettingsFilePath().parent_path() / "friends";
}

std::filesystem::path SessionTokenPath() {
    return SettingsFilePath().parent_path() / "online_session.ini";
}

std::optional<SessionToken> LoadSessionToken(const std::filesystem::path& File) {
    std::ifstream In(File);
    if (!In) return std::nullopt;
    SessionToken S;
    for (const auto& [K, V] : ParseSettingsStream(In)) {
        if (K == "token")
            S.Token = V;
        else if (K == "server")
            S.Server = V;
        else if (K == "register")
            S.RegisterUrl = V;
        else if (K == "pseudo")
            S.Pseudo = V;
        else if (K == "pid") {
            uint32_t N = 0;
            const auto R = std::from_chars(V.data(), V.data() + V.size(), N, 16);
            if (!V.empty() && R.ec == std::errc{} && R.ptr == V.data() + V.size()) S.Pid = N;
        } else if (K == "saved_at") {
            int64_t Ts = 0;
            const auto R = std::from_chars(V.data(), V.data() + V.size(), Ts);
            if (!V.empty() && R.ec == std::errc{} && R.ptr == V.data() + V.size()) S.SavedAt = Ts;
        }
    }
    return (S.Token.empty() || !S.Pid) ? std::nullopt : std::optional<SessionToken>(S);
}

bool SaveSessionToken(const SessionToken& S, const std::filesystem::path& File) {
    if (S.Token.empty() || !S.Pid) return false;
    char PidBuf[16];
    std::snprintf(PidBuf, sizeof(PidBuf), "%08x", S.Pid);
    std::error_code Ec;
    if (!File.parent_path().empty()) std::filesystem::create_directories(File.parent_path(), Ec);
    auto Tmp = File;
    Tmp += ".tmp";
    {
        std::ofstream Out(Tmp, std::ios::binary | std::ios::trunc);
        if (!Out) return false;
        Out << "token=" << S.Token << "\nserver=" << S.Server << "\nregister=" << S.RegisterUrl << "\npid=" << PidBuf
            << "\npseudo=" << S.Pseudo << "\nsaved_at=" << S.SavedAt << "\n";
        if (!Out.flush()) return false;
    }
    std::filesystem::rename(Tmp, File, Ec);
    if (Ec) {
        std::filesystem::remove(Tmp, Ec);
        return false;
    }
    return true;
}

void ClearSessionToken(const std::filesystem::path& File) {
    std::error_code Ec;
    std::filesystem::remove(File, Ec);
}

} // namespace SplatPortEngine::Runtime::Online
