#include "Online/Backends/SplatPcServer/SplatPcServerBackend.hpp"
#include "Online/Backends/SplatPcServer/Boss/BossSchedule.hpp"
#include "Utils.hpp"

#include <cstdio>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace BackendDetail {

constexpr auto SignInWait = std::chrono::seconds(10);
constexpr const char* Nncs1Host = "nncs1.app.nintendowifi.net";
constexpr const char* Nncs2Host = "nncs2.app.nintendowifi.net";

std::filesystem::path DirectoryFromEnv(const char* Name, const std::filesystem::path& Fallback) {
    const std::string Value = Utils::GetEnv(Name);
    return Value.empty() ? Fallback : std::filesystem::path(Value);
}

} // namespace BackendDetail

BackendDescriptor SplatPcServerBackend::Descriptor() {
    return {"splatpc-server", "SplatPC Server",
            "Plays online through a SplatPC server UDP router (no direct P2P or IP leaks)."};
}

SplatPcServerBackend::SplatPcServerBackend() = default;

SplatPcServerBackend::~SplatPcServerBackend() {
    Shutdown();
}

BackendDescriptor SplatPcServerBackend::Describe() const {
    return Descriptor();
}

Net::NetPolicy::Options SplatPcServerBackend::BuildPolicyOptions() const {
    uint32_t Server = 0;
    Net::NetPolicy::ParseIpv4(Address.Host, Server);

    Net::NetPolicy::Options Options;
    Options.Online = !Net::NetPolicy::IsLoopback(Server);
    Options.LocalPid = LocalIdentity.Pid;
    Options.ServerAddress = Server;
    Options.ServerPort = Address.Port;
    Options.RouterPort = Address.Port;
    Options.UseVirtualNncs = true;
    Options.Nncs1Address = Net::VirtualNncs1Address;
    Options.Nncs2Address = Net::VirtualNncs2Address;
    Options.Names.emplace_back(BackendDetail::Nncs1Host, Options.Nncs1Address);
    Options.Names.emplace_back(BackendDetail::Nncs2Host, Options.Nncs2Address);
    return Options;
}

void SplatPcServerBackend::Boot(const std::filesystem::path& SettingsDir) {
    Shutdown();
    Sockets.reset();

    GameDir = SettingsDir;
    BossDir = BackendDetail::DirectoryFromEnv("SPLATPORT_BOSS_DIR", GameDir / "boss");
    BootError.clear();

    RefreshProblems();
    if (!Problems.empty()) {
        for (const std::string& Problem : Problems)
            Utils::TraceLog(Utils::LogLevel::Error, "online", "SplatPC Server backend not started: %s",
                            Problem.c_str());
        return;
    }

    try {
        LocalIdentity = LoadOrCreateIdentity(GameDir / "online_identity.ini");
    } catch (const std::exception& E) {
        BootError = E.what();
        Utils::TraceLog(Utils::LogLevel::Error, "online", "SplatPC Server backend not started: %s", E.what());
        return;
    }

    ActiveConfig = Config;
    ParseServerAddress(ActiveConfig.Server, Address);
    const Net::NetPolicy::Options PolicyOpts = BuildPolicyOptions();
    Sockets = std::make_unique<Net::SocketLayer>(PolicyOpts);

    for (const std::string& Problem : Boss::WriteBossFiles(BossDir, Boss::UnixMicrosNow()))
        Utils::TraceLog(Utils::LogLevel::Warning, "boss", "%s", Problem.c_str());

    Online.store(true, std::memory_order_release);
    Session.Start(ActiveConfig, LocalIdentity, PolicyOpts.ServerAddress, Address.Port, Router, *Sockets, GameDir);
    FriendsDir = BackendDetail::DirectoryFromEnv("SPLATPORT_FRIENDS_DIR", GameDir / "friends");
    Friends.Start(PolicyOpts.ServerAddress, Address.Port, LocalIdentity.Pid, LocalIdentity.Password,
                  ActiveConfig.Pseudo, FriendsDir);
    Utils::TraceLog(Utils::LogLevel::Info, "online", "SplatPC Server backend (full router): %s as '%s' (pid %08x)",
                    ActiveConfig.Server.c_str(), ActiveConfig.Pseudo.c_str(), LocalIdentity.Pid);
}

void SplatPcServerBackend::Shutdown() {
    Friends.Stop();
    Online.store(false, std::memory_order_release);
    Session.Stop();
    Router.Stop();
    if (Sockets) {
        Sockets->SetRouter(nullptr);
        Sockets->CloseAll();
    }
}

uint32_t SplatPcServerBackend::GetPrincipalId() const {
    return IsOnline() ? LocalIdentity.Pid : 0u;
}

std::string SplatPcServerBackend::GetAccountId() const {
    return IsOnline() ? "rb" + FormatPid(LocalIdentity.Pid) : std::string();
}

std::string SplatPcServerBackend::GetMiiNameUtf8() const {
    return IsOnline() ? ActiveConfig.Pseudo : Config.Pseudo;
}

bool SplatPcServerBackend::AcquireNexToken(uint32_t GameServerId, NexAuthToken& OutToken, std::string& OutError) {
    OutToken = {};

    if (!IsOnline()) {
        OutError = !BootError.empty()  ? BootError
                   : !Problems.empty() ? Problems.front()
                                       : "Online connection is not started (SplatPC Server backend).";
        return false;
    }

    // Both UDP auth (version check + signup) and SPRT router registration must finish before matchmaking.
    if (!Session.WaitForSignIn(BackendDetail::SignInWait, OutError)) return false;

    char Token[48]{};
    std::snprintf(Token, sizeof(Token), "rbrew1:%08x:%08x", LocalIdentity.Pid, GameServerId);

    OutToken.Host = Address.Host;
    OutToken.Port = Address.Port;
    OutToken.NexPassword = LocalIdentity.Password;
    OutToken.Token = Token;
    return true;
}

bool SplatPcServerBackend::NeedsStartupPrompt() const {
    return !Problems.empty() || !BootError.empty();
}

void SplatPcServerBackend::RefreshProblems() {
    Problems = ValidateConfig(Config);
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
