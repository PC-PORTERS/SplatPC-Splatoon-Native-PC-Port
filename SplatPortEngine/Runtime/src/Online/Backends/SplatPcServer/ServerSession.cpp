#include "Online/Backends/SplatPcServer/ServerSession.hpp"
#include "Online/Backends/SplatPcServer/Friends/FriendsRelay.hpp"
#include "Online/Backends/SplatPcServer/HttpTransport.hpp"
#include "Online/Backends/SplatPcServer/LoginFlow.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace SessionDetail {

constexpr int HttpTimeoutMs = 6000;
constexpr auto RouterAckTimeout = std::chrono::seconds(5);
constexpr auto RelayInterval = std::chrono::seconds(5);
constexpr auto RetryInterval = std::chrono::seconds(30);

} // namespace SessionDetail

ServerSession::~ServerSession() {
    Stop();
}

void ServerSession::Start(ServerConfig NewConfig, Identity NewId, uint32_t ServerAddr, uint16_t DefaultRouterPort,
                          Net::RouterClient& RouterRef, Net::SocketLayer& SocketsRef, std::filesystem::path NewGameDir,
                          std::filesystem::path NewFriendsDir) {
    Stop();

    Config = std::move(NewConfig);
    Id = std::move(NewId);
    ServerAddrHost = ServerAddr;
    FallbackRouterPort = DefaultRouterPort;
    Router = &RouterRef;
    Sockets = &SocketsRef;
    GameDir = std::move(NewGameDir);
    FriendsDir = std::move(NewFriendsDir);

    {
        std::lock_guard Lock(Mutex);
        StopRequested = false;
        Current = {Phase::Connecting, "Connecting to server..."};
    }
    Worker = std::thread([this] { Run(); });
}

void ServerSession::Stop() {
    Net::RouterClient* ActiveRouter = nullptr;
    {
        std::lock_guard Lock(Mutex);
        StopRequested = true;
        ActiveRouter = Router;
    }
    if (ActiveRouter) ActiveRouter->Stop();
    Wake.notify_all();
    if (Worker.joinable()) Worker.join();

    std::lock_guard Lock(Mutex);
    Router = nullptr;
    Sockets = nullptr;
    Current = {};
}

ServerSession::Snapshot ServerSession::GetSnapshot() const {
    std::lock_guard Lock(Mutex);
    return Current;
}

bool ServerSession::WaitForSignIn(std::chrono::milliseconds Timeout, std::string& OutError) {
    std::unique_lock Lock(Mutex);
    Wake.wait_for(Lock, Timeout, [this] { return Current.State != Phase::Connecting; });

    switch (Current.State) {
    case Phase::SignedIn: return true;
    case Phase::Connecting: OutError = "Timed out while signing in to the server."; return false;
    case Phase::Idle: OutError = "The online session was not started."; return false;
    case Phase::Failed: OutError = Current.Message; return false;
    }
    return false;
}

void ServerSession::SetState(Phase State, std::string Message) {
    {
        std::lock_guard Lock(Mutex);
        Current = {State, std::move(Message)};
    }
    Wake.notify_all();
}

bool ServerSession::WaitOrStop(std::chrono::seconds Duration) {
    std::unique_lock Lock(Mutex);
    return Wake.wait_for(Lock, Duration, [this] { return StopRequested; });
}

bool ServerSession::StartAndWaitRouter(uint16_t Port, std::string& OutError) {
    if (!Router || !Sockets) {
        OutError = "Router transport unavailable.";
        return false;
    }

    auto Deliver = [Target = Sockets](const SocketEndpoint& Src, const uint8_t* Data, size_t Size) {
        Target->DeliverFromRouter(Src, Data, Size);
    };
    if (!Router->Start(Id.Pid, ServerAddrHost, Port, std::move(Deliver), OutError)) return false;
    Sockets->SetRouter(Router);
    if (!Router->WaitRegistered(SessionDetail::RouterAckTimeout, OutError)) {
        DetachRouter();
        return false;
    }
    return true;
}

void ServerSession::DetachRouter() {
    if (Sockets) Sockets->SetRouter(nullptr);
    if (Router) Router->Stop();
}

void ServerSession::Run() {
    if (Config.RegisterUrl.empty()) {
        while (!StopRequested) {
            std::string Err;
            SetState(Phase::Connecting, "Connecting to UDP router...");
            if (StartAndWaitRouter(FallbackRouterPort, Err)) {
                SetState(Phase::SignedIn, "UDP router ready (NEX-only mode).");
                WaitOrStop(std::chrono::hours(24 * 365));
                break;
            }
            Utils::TraceLog(Utils::LogLevel::Warning, "online", "router failed: %s", Err.c_str());
            SetState(Phase::Failed, Err);
            if (WaitOrStop(SessionDetail::RetryInterval)) break;
        }
        DetachRouter();
        return;
    }

    std::string BaseUrl;
    std::string RegisterPath;
    if (!SplitUrl(Config.RegisterUrl, BaseUrl, RegisterPath)) {
        SetState(Phase::Failed, "Invalid Register URL.");
        return;
    }

    const auto Transport = MakeHttpTransport(BaseUrl, SessionDetail::HttpTimeoutMs);
    if (!Transport) {
        SetState(Phase::Failed, "Cannot initialize the HTTP transport.");
        return;
    }

    SignInResult Result;
    while (true) {
        SetState(Phase::Connecting, "Connecting to server...");
        Result = SignIn(*Transport, Config, Id, GameDir);
        if (Result.Ok) {
            std::string RouterErr;
            if (StartAndWaitRouter(Result.RouterPort, RouterErr)) break;
            Result.Ok = false;
            Result.Error = std::move(RouterErr);
        }

        Utils::TraceLog(Utils::LogLevel::Warning, "online", "sign-in failed: %s", Result.Error.c_str());
        SetState(Phase::Failed, Result.Error);
        if (WaitOrStop(SessionDetail::RetryInterval)) return;
    }

    SetState(Phase::SignedIn, "Signed in as " + Config.Pseudo + " (routed).");
    Utils::TraceLog(Utils::LogLevel::Info, "online", "signed in as %s (pid %08x, router port %u)",
                    Config.Pseudo.c_str(), Id.Pid, unsigned(Result.RouterPort));

    Friends::FriendsRelay Relay(*Transport, Id.Pid, Id.Password, Config.Pseudo, GameDir, FriendsDir,
                                BuildClientProof());
    Relay.SetInitialToken(Result.Token);

    while (true) {
        Relay.Step();
        if (WaitOrStop(SessionDetail::RelayInterval)) break;
    }
    DetachRouter();
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
