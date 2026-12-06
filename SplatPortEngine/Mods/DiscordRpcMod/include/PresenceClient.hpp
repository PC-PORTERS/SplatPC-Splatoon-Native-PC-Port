#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace SplatPortEngine::Mods::DiscordRpc {

class IpcTransport;

enum class RpcLogLevel {
    Info,
    Warning,
    Error,
    Debug,
};

struct PresenceActivity {
    std::string State{"Title Screen"};
    std::string Details{"In Menus"};
    std::string LargeImage{"default"};
    std::string LargeText{"Splatoon Native PC Port"};
};

// Manages the background Discord Rich Presence worker and activity updates.
class PresenceClient {
public:
    using LogCallback = void (*)(RpcLogLevel Level, const char* Message);

    PresenceClient() = default;
    ~PresenceClient();

    PresenceClient(const PresenceClient&) = delete;
    PresenceClient& operator=(const PresenceClient&) = delete;

    bool Start(const char* ModsDir, LogCallback LoggerFn);
    void Shutdown();

    void UpdateActivity(const PresenceActivity& NextActivity);
    bool IsRunning() const;

private:
    void WorkerLoop();
    bool SendHandshake(IpcTransport& Transport, const std::string& ClientId);
    bool SendActivity(IpcTransport& Transport, uint32_t Nonce, const PresenceActivity& ActiveData);
    void Log(RpcLogLevel Level, const std::string& Message) const;

    LogCallback Logger{nullptr};
    std::atomic<bool> Running{false};
    std::thread WorkerThread;
    std::mutex StateMutex;
    std::condition_variable WakeCondition;
    PresenceActivity Activity;
    bool Dirty{true};
    int64_t StartTime{0};
    std::string ConfiguredClientId;
};

} // namespace SplatPortEngine::Mods::DiscordRpc
