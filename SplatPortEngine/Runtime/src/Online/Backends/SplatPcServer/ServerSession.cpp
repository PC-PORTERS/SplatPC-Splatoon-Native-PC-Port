#include "Online/Backends/SplatPcServer/ServerSession.hpp"
#include "Online/Backends/SplatPcServer/LoginFlow.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace SessionDetail {

constexpr int AuthTimeoutMs = 6000;
constexpr auto RouterAckTimeout = std::chrono::seconds(5);
constexpr auto RetryInterval = std::chrono::seconds(30);

} // namespace SessionDetail

ServerSession::~ServerSession() {
    Stop();
}

void ServerSession::Start(ServerConfig NewConfig, Identity NewId, uint32_t ServerAddr, uint16_t ServerPort,
                          Net::RouterClient& RouterRef, Net::SocketLayer& SocketsRef,
                          std::filesystem::path NewGameDir) {
    Stop();

    Config = std::move(NewConfig);
    Id = std::move(NewId);
    ServerAddrHost = ServerAddr;
    ServerPortHost = ServerPort;
    Router = &RouterRef;
    Sockets = &SocketsRef;
    GameDir = std::move(NewGameDir);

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
    while (!StopRequested) {
        SetState(Phase::Connecting, "Signing in to server...");
        SignInResult Result;
        {
            auto Transport = MakePrudpAuthTransport(ServerAddrHost, ServerPortHost, SessionDetail::AuthTimeoutMs);
            Result = SignIn(*Transport, Config, Id, GameDir);
        }

        if (Result.Ok) {
            SetState(Phase::Connecting, "Connecting to UDP router...");
            std::string RouterErr;
            if (StartAndWaitRouter(ServerPortHost, RouterErr)) break;
            Result.Ok = false;
            Result.Error = std::move(RouterErr);
        }

        Utils::TraceLog(Utils::LogLevel::Warning, "online", "sign-in failed: %s", Result.Error.c_str());
        SetState(Phase::Failed, Result.Error);
        if (WaitOrStop(SessionDetail::RetryInterval)) return;
    }

    if (StopRequested) return;

    SetState(Phase::SignedIn, "Signed in as " + Config.Pseudo + " (routed).");
    Utils::TraceLog(Utils::LogLevel::Info, "online", "signed in as %s (pid %08x, port %u)", Config.Pseudo.c_str(),
                    Id.Pid, unsigned(ServerPortHost));

    while (!WaitOrStop(std::chrono::hours(24))) {}
    DetachRouter();
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
