#include "PresenceClient.hpp"
#include "IpcTransport.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>

namespace SplatPortEngine::Mods::DiscordRpc {

static constexpr const char* ForbiddenLegacyClientId = "390198031590785024";

static std::string EscapeJson(const std::string& Input) {
    std::string Output;
    Output.reserve(Input.size() + 8);

    for (char Ch : Input) {
        if (Ch == '"')
            Output += "\\\"";
        else if (Ch == '\\')
            Output += "\\\\";
        else if (Ch == '\n')
            Output += "\\n";
        else if (Ch == '\r')
            Output += "\\r";
        else if (Ch == '\t')
            Output += "\\t";
        else
            Output += Ch;
    }

    return Output;
}

static std::string TrimLine(std::string Line) {
    while (!Line.empty() && (Line.back() == '\r' || Line.back() == '\n' || Line.back() == ' ' || Line.back() == '\t'))
        Line.pop_back();
    while (!Line.empty() && (Line.front() == ' ' || Line.front() == '\t')) Line.erase(Line.begin());
    return Line;
}

static std::string ReadClientIdFile(const std::string& FilePath) {
    std::ifstream File(FilePath);
    if (!File.is_open()) return {};

    std::string Line;
    while (std::getline(File, Line)) {
        Line = TrimLine(std::move(Line));
        if (Line.empty() || Line[0] == '#' || (Line.size() >= 2 && Line[0] == '/' && Line[1] == '/')) continue;
        if (Line != ForbiddenLegacyClientId) return Line;
    }

    return {};
}

static std::string ResolveClientId(const char* ModsDir) {
    if (const char* EnvId = std::getenv("SPLATPORT_DISCORD_APP_ID")) {
        if (*EnvId) return EnvId;
    }

    if (const char* LegacyEnvId = std::getenv("RBREW_DISCORD_APP_ID")) {
        if (*LegacyEnvId) return LegacyEnvId;
    }

    if (ModsDir && *ModsDir) {
        const std::string ModsFile = std::string(ModsDir) + "/discord_app_id.txt";
        if (std::string FromMods = ReadClientIdFile(ModsFile); !FromMods.empty()) return FromMods;
    }

    if (std::string FromCwd = ReadClientIdFile("discord_app_id.txt"); !FromCwd.empty()) return FromCwd;

    // Rich Presence stays off unless the user configures their own Discord application ID.
    return {};
}

PresenceClient::~PresenceClient() {
    Shutdown();
}

bool PresenceClient::Start(const char* ModsDir, LogCallback LoggerFn) {
    if (Running.load()) return true;

    Logger = LoggerFn;
    ConfiguredClientId = ResolveClientId(ModsDir);
    if (ConfiguredClientId.empty()) {
        Log(RpcLogLevel::Debug, "No Discord app ID configured (set SPLATPORT_DISCORD_APP_ID or create "
                                "discord_app_id.txt); Rich Presence inactive");
        return false;
    }

    StartTime =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    Dirty = true;
    Running.store(true);
    WorkerThread = std::thread(&PresenceClient::WorkerLoop, this);
    return true;
}

void PresenceClient::Shutdown() {
    if (!Running.exchange(false)) return;

    WakeCondition.notify_all();
    if (WorkerThread.joinable()) WorkerThread.join();
}

void PresenceClient::UpdateActivity(const PresenceActivity& NextActivity) {
    {
        std::lock_guard<std::mutex> Lock(StateMutex);
        if (!NextActivity.State.empty()) Activity.State = NextActivity.State;
        if (!NextActivity.Details.empty()) Activity.Details = NextActivity.Details;
        if (!NextActivity.LargeImage.empty()) Activity.LargeImage = NextActivity.LargeImage;
        if (!NextActivity.LargeText.empty()) Activity.LargeText = NextActivity.LargeText;
        Dirty = true;
    }
    WakeCondition.notify_one();
}

bool PresenceClient::IsRunning() const {
    return Running.load();
}

void PresenceClient::Log(RpcLogLevel Level, const std::string& Message) const {
    if (Logger) Logger(Level, Message.c_str());
}

bool PresenceClient::SendHandshake(IpcTransport& Transport, const std::string& ClientId) {
    const std::string Payload = "{\"v\":1,\"client_id\":\"" + EscapeJson(ClientId) + "\"}";
    if (!Transport.WriteFrame(0u, Payload)) return false;

    uint32_t RespOpcode = 0;
    std::string RespPayload;
    if (!Transport.ReadFrame(RespOpcode, RespPayload, 3000u)) return false;

    if (RespOpcode != 1u) {
        Log(RpcLogLevel::Error, "Handshake error (opcode " + std::to_string(RespOpcode) + "): " + RespPayload);
        return false;
    }

    if (!RespPayload.empty() && RespPayload.find("DISPATCH") == std::string::npos &&
        RespPayload.find("READY") == std::string::npos) {
        Log(RpcLogLevel::Info, "Unexpected handshake response: " + RespPayload);
        return false;
    }

    return true;
}

bool PresenceClient::SendActivity(IpcTransport& Transport, uint32_t Nonce, const PresenceActivity& ActiveData) {
    const uint32_t Pid = IpcTransport::CurrentProcessId();
    std::string Payload = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(Pid) +
                          ",\"activity\":{\"state\":\"" + EscapeJson(ActiveData.State) + "\",\"details\":\"" +
                          EscapeJson(ActiveData.Details) + "\",\"timestamps\":{\"start\":" + std::to_string(StartTime) +
                          "}";

    if (!ActiveData.LargeImage.empty()) {
        Payload += ",\"assets\":{\"large_image\":\"" + EscapeJson(ActiveData.LargeImage) + "\"";
        if (!ActiveData.LargeText.empty()) {
            Payload += ",\"large_text\":\"" + EscapeJson(ActiveData.LargeText) + "\"";
        }
        Payload += "}";
    }

    Payload += "}},\"nonce\":\"" + std::to_string(Nonce) + "\"}";

    if (!Transport.WriteFrame(1u, Payload)) return false;

    // Drain the response frame so the IPC buffer does not back up.
    uint32_t RespOpcode = 0;
    std::string RespPayload;
    Transport.ReadFrame(RespOpcode, RespPayload, 1500u);
    return true;
}

void PresenceClient::WorkerLoop() {
    uint32_t Nonce = 1;
    IpcTransport Transport;

    while (Running.load()) {
        if (!Transport.IsOpen() && Transport.Open()) {
            if (!SendHandshake(Transport, ConfiguredClientId)) {
                Transport.Close();
            } else {
                Log(RpcLogLevel::Info, "Connected to Discord Rich Presence (Client ID: " + ConfiguredClientId + ")");
                std::lock_guard<std::mutex> Lock(StateMutex);
                Dirty = true;
            }
        }

        if (Transport.IsOpen()) {
            PresenceActivity PendingActivity;
            bool NeedSend = false;
            {
                std::lock_guard<std::mutex> Lock(StateMutex);
                if (Dirty) {
                    PendingActivity = Activity;
                    Dirty = false;
                    NeedSend = true;
                }
            }

            if (NeedSend && !SendActivity(Transport, Nonce++, PendingActivity)) {
                Transport.Close();
            }
        }

        std::unique_lock<std::mutex> Lock(StateMutex);
        const int WaitSeconds = Transport.IsOpen() ? 15 : 5;
        WakeCondition.wait_for(Lock, std::chrono::seconds(WaitSeconds), [&] { return !Running.load() || Dirty; });
    }

    Transport.Close();
}

} // namespace SplatPortEngine::Mods::DiscordRpc
