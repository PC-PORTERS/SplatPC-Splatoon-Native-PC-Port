#pragma once

#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"
#include "Online/Backends/SplatPcServer/Net/SocketLayer.hpp"
#include "Online/Backends/SplatPcServer/ServerConfig.hpp"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

// Signs in to the community server, registers on the SPRT UDP router, and runs the friends relay.
// Both HTTP sign-in (when configured) and router registration are mandatory; failures are reported and retried.
class ServerSession {
public:
    enum class Phase { Idle, Connecting, SignedIn, Failed };

    struct Snapshot {
        Phase State{Phase::Idle};
        std::string Message;
    };

    ServerSession() = default;
    ~ServerSession();

    ServerSession(const ServerSession&) = delete;
    ServerSession& operator=(const ServerSession&) = delete;

    void Start(ServerConfig Config, Identity Id, uint32_t ServerAddrHost, uint16_t FallbackRouterPort,
               Net::RouterClient& Router, Net::SocketLayer& Sockets, std::filesystem::path GameDir,
               std::filesystem::path FriendsDir);
    void Stop();

    Snapshot GetSnapshot() const;
    bool WaitForSignIn(std::chrono::milliseconds Timeout, std::string& OutError);

private:
    void Run();
    bool StartAndWaitRouter(uint16_t Port, std::string& OutError);
    void DetachRouter();
    void SetState(Phase State, std::string Message);
    bool WaitOrStop(std::chrono::seconds Duration);

    mutable std::mutex Mutex;
    std::condition_variable Wake;
    Snapshot Current;
    bool StopRequested{false};
    std::thread Worker;

    ServerConfig Config;
    Identity Id;
    uint32_t ServerAddrHost{0};
    uint16_t FallbackRouterPort{0};
    Net::RouterClient* Router{nullptr};
    Net::SocketLayer* Sockets{nullptr};
    std::filesystem::path GameDir;
    std::filesystem::path FriendsDir;
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
