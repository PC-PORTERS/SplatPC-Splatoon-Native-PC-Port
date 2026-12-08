#include "PresenceClient.hpp"
#include "Utils.hpp"

#include <discord_rpc.h>

#include <chrono>

namespace SplatPortEngine::Mods::DiscordRpc {

static PresenceClient* ActiveClientInstance = nullptr;
static PresenceClient::LogCallback ActiveLogger = nullptr;

std::string ResolveClientId() {
    if (const std::string EnvId = Utils::GetEnv("SPLATPORT_DISCORD_APP_ID"); !EnvId.empty()) {
        return EnvId;
    }

    return DefaultApplicationId;
}

PresenceClient::~PresenceClient() {
    Shutdown();
}

void PresenceClient::HandleReady(const void* Request) {
    const auto* User = static_cast<const DiscordUser*>(Request);
    if (!ActiveLogger) {
        return;
    }

    std::string Message = "Connected to Discord Rich Presence";
    if (User && User->username && *User->username) {
        Message += " as ";
        Message += User->username;
    }
    if (ActiveClientInstance && !ActiveClientInstance->ConfiguredClientId.empty()) {
        Message += " (Client ID: " + ActiveClientInstance->ConfiguredClientId + ")";
    }
    ActiveLogger(RpcLogLevel::Info, Message.c_str());
}

void PresenceClient::HandleDisconnected(int ErrorCode, const char* Message) {
    if (!ActiveLogger) {
        return;
    }

    const std::string Text =
        "Discord Rich Presence disconnected (" + std::to_string(ErrorCode) + "): " + (Message ? Message : "unknown");
    ActiveLogger(RpcLogLevel::Warning, Text.c_str());
}

void PresenceClient::HandleErrored(int ErrorCode, const char* Message) {
    if (!ActiveLogger) {
        return;
    }

    const std::string Text =
        "Discord Rich Presence error (" + std::to_string(ErrorCode) + "): " + (Message ? Message : "unknown");
    ActiveLogger(RpcLogLevel::Error, Text.c_str());
}

bool PresenceClient::Start(LogCallback LoggerFn) {
    std::lock_guard<std::mutex> Lock(StateMutex);
    if (Running.load()) {
        return true;
    }

    Logger = LoggerFn;
    ActiveLogger = LoggerFn;
    ActiveClientInstance = this;

    ConfiguredClientId = ResolveClientId();
    if (ConfiguredClientId.empty()) {
        Log(RpcLogLevel::Warning, "Discord app ID resolved empty; Rich Presence inactive");
        ActiveClientInstance = nullptr;
        ActiveLogger = nullptr;
        return false;
    }

    StartTime =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();

    DiscordEventHandlers Handlers{};
    Handlers.ready = [](const DiscordUser* User) { PresenceClient::HandleReady(User); };
    Handlers.disconnected = &PresenceClient::HandleDisconnected;
    Handlers.errored = &PresenceClient::HandleErrored;

    Discord_Initialize(ConfiguredClientId.c_str(), &Handlers, 0, nullptr);
    Running.store(true);

    ApplyPresenceLocked();
    Log(RpcLogLevel::Info, "Discord Rich Presence initialized (Client ID: " + ConfiguredClientId + ")");
    return true;
}

void PresenceClient::Shutdown() {
    std::lock_guard<std::mutex> Lock(StateMutex);
    if (!Running.exchange(false)) {
        return;
    }

    Discord_ClearPresence();
    Discord_Shutdown();

    if (ActiveClientInstance == this) {
        ActiveClientInstance = nullptr;
        ActiveLogger = nullptr;
    }
    Logger = nullptr;
}

void PresenceClient::UpdateActivity(const PresenceActivity& NextActivity) {
    std::lock_guard<std::mutex> Lock(StateMutex);
    if (!Running.load()) {
        return;
    }

    if (!NextActivity.State.empty()) {
        Activity.State = NextActivity.State;
    }
    if (!NextActivity.Details.empty()) {
        Activity.Details = NextActivity.Details;
    }
    if (!NextActivity.LargeImage.empty()) {
        Activity.LargeImage = NextActivity.LargeImage;
    }
    if (!NextActivity.LargeText.empty()) {
        Activity.LargeText = NextActivity.LargeText;
    }
    if (!NextActivity.ButtonLabel.empty()) {
        Activity.ButtonLabel = NextActivity.ButtonLabel;
    }
    if (!NextActivity.ButtonUrl.empty()) {
        Activity.ButtonUrl = NextActivity.ButtonUrl;
    }

    ApplyPresenceLocked();
}

void PresenceClient::PollCallbacks() {
    std::lock_guard<std::mutex> Lock(StateMutex);
    if (!Running.load()) {
        return;
    }

    Discord_RunCallbacks();
}

bool PresenceClient::IsRunning() const {
    return Running.load();
}

const std::string& PresenceClient::ClientId() const {
    return ConfiguredClientId;
}

void PresenceClient::ApplyPresenceLocked() {
    DiscordRichPresence RichPresence{};
    RichPresence.state = Activity.State.c_str();
    RichPresence.details = Activity.Details.c_str();
    RichPresence.startTimestamp = StartTime;
    RichPresence.largeImageKey = Activity.LargeImage.c_str();
    RichPresence.largeImageText = Activity.LargeText.c_str();
    if (!Activity.ButtonLabel.empty() && !Activity.ButtonUrl.empty()) {
        RichPresence.buttons[0].label = Activity.ButtonLabel.c_str();
        RichPresence.buttons[0].url = Activity.ButtonUrl.c_str();
    }
    Discord_UpdatePresence(&RichPresence);
}

void PresenceClient::Log(RpcLogLevel Level, const std::string& Message) const {
    if (Logger) {
        Logger(Level, Message.c_str());
    }
}

} // namespace SplatPortEngine::Mods::DiscordRpc
