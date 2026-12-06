#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace SplatPortEngine::Runtime::Online {

inline constexpr uint32_t NexTokenSize = 0x25Cu;
inline constexpr uint32_t AccountPidBase = 0x7F000000u;
inline constexpr uint32_t AccountPidSpan = 0x01000000u;
inline constexpr std::string_view PublicServer = "173.249.46.125:60000";
inline constexpr std::string_view PublicNncs1 = "173.249.46.125";
inline constexpr std::string_view PublicNncs2 = "13.140.129.165";
inline constexpr std::string_view PublicRegister = "https://splatoonline.duckdns.org/register";

struct Identity {
    uint32_t Pid{0};
    std::string Password;
};

struct SessionToken {
    std::string Token;
    std::string Server;
    std::string RegisterUrl;
    uint32_t Pid{0};
    std::string Pseudo;
    int64_t SavedAt{0};
};

struct OnlineConfig {
    bool Online{false};
    std::string Host;
    uint16_t Port{0};
    bool Account{false};
    std::string AccountUrl;
};

bool IsValidIdentity(const Identity& Id);
std::optional<Identity> ParseIdentity(std::istream& In);
Identity LoadOrCreateIdentity(const std::filesystem::path& File, uint32_t PidBase = 0x10000000u,
                              uint32_t PidSpan = 0x6FFFFFFFu);
bool ParseServerAddress(const std::string& Text, std::string& Host, uint16_t& Port);
std::u16string ToMiiName(const std::string& Utf8, std::u16string_view Fallback);
void FillNexToken(uint8_t* Out, std::string_view Token, std::string_view Password, std::string_view Host,
                  uint16_t Port);

void SetSessionOffline(bool Offline);
bool IsSessionOffline();
void NotifyOnlineConfigChanged();
OnlineConfig GetOnlineConfig();
const Identity& GetLocalIdentity();
std::string GetPseudo();
std::string ResolveAccountUrl();
std::string ResolveRegisterUrl(const OnlineConfig& Cfg);
std::string ResolveDnsOverride(const OnlineConfig& Cfg);
std::filesystem::path GetFriendsDirectory();
std::filesystem::path SessionTokenPath();
std::optional<SessionToken> LoadSessionToken(const std::filesystem::path& File = SessionTokenPath());
bool SaveSessionToken(const SessionToken& Token, const std::filesystem::path& File = SessionTokenPath());
void ClearSessionToken(const std::filesystem::path& File = SessionTokenPath());

} // namespace SplatPortEngine::Runtime::Online
