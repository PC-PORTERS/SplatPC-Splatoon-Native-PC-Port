#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace SplatPortEngine::Mods::DiscordRpc {

inline constexpr const char* DefaultApplicationId = "1579974725302751455";
inline constexpr const char* DefaultButtonLabel = "GitHub";
inline constexpr const char* DefaultButtonUrl = "https://github.com/PC-PORTERS/SplatPC-Splatoon-Native-PC-Port";

enum class RpcLogLevel : uint8_t {
    Info,
    Warning,
    Error,
    Debug,
};

struct PresenceActivity {
    std::string State{"Booting Game"};
    std::string Details{"Loading..."};
    std::string LargeImage{"logo"};
    std::string LargeText{"Splatoon Native PC Port"};
    std::string ButtonLabel{DefaultButtonLabel};
    std::string ButtonUrl{DefaultButtonUrl};
};

// Resolves the Discord application ID from SPLATPORT_DISCORD_APP_ID or DefaultApplicationId.
std::string ResolveClientId();

// Manages Discord Rich Presence lifecycle and activity updates via eden-emulator/discord-rpc.
class PresenceClient {
public:
    using LogCallback = void (*)(RpcLogLevel Level, const char* Message);

    PresenceClient() = default;
    ~PresenceClient();

    PresenceClient(const PresenceClient&) = delete;
    PresenceClient& operator=(const PresenceClient&) = delete;
    PresenceClient(PresenceClient&&) = delete;
    PresenceClient& operator=(PresenceClient&&) = delete;

    bool Start(LogCallback LoggerFn);
    void Shutdown();

    void UpdateActivity(const PresenceActivity& NextActivity);
    void PollCallbacks();
    bool IsRunning() const;
    const std::string& ClientId() const;

private:
    static void HandleReady(const void* Request);
    static void HandleDisconnected(int ErrorCode, const char* Message);
    static void HandleErrored(int ErrorCode, const char* Message);

    void ApplyPresenceLocked();
    void Log(RpcLogLevel Level, const std::string& Message) const;

    LogCallback Logger{nullptr};
    std::atomic<bool> Running{false};
    mutable std::mutex StateMutex;
    PresenceActivity Activity;
    int64_t StartTime{0};
    std::string ConfiguredClientId;
};

} // namespace SplatPortEngine::Mods::DiscordRpc
