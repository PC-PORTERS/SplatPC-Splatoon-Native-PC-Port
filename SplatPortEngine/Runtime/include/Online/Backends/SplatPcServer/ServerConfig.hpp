#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

// Community server proposed on a first launch. Every value can be replaced in the startup popup or settings.ini.
namespace ServerDefaults {

inline constexpr std::string_view Server = "173.249.46.125:60000";
inline constexpr std::string_view RegisterUrl = "https://splatoonline.duckdns.org/register";

} // namespace ServerDefaults

struct ServerConfig {
    std::string Pseudo;
    std::string Server;        // IPv4:port of the NEX authentication server (UDP).
    std::string RegisterUrl;   // HTTPS address of the sign-up route (empty for NEX-only / lab servers).
    std::string RegisterToken; // Optional token when the server uses "registration": "token".
    std::string Nncs1;
    std::string Nncs2;
};

struct ServerAddress {
    std::string Host;
    uint16_t Port{0};
};

bool ParseServerAddress(const std::string& Text, ServerAddress& Out);
bool IsValidPseudo(const std::string& Pseudo);

// Reads settings.ini, then lets SPLATPORT_* environment variables win.
ServerConfig LoadServerConfig(const std::filesystem::path& SettingsPath);
bool SaveServerConfig(const ServerConfig& Config, const std::filesystem::path& SettingsPath);

// Addresses the game's NNCS host names are redirected to; derived from the server when left empty.
ServerConfig WithResolvedNncs(ServerConfig Config);

// Human readable problems; an empty list means the configuration can be used to go online.
std::vector<std::string> ValidateConfig(const ServerConfig& Config);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
