#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

// Community server proposed on a first launch. Every value can be replaced in the startup popup or settings.ini.
namespace ServerDefaults {

inline constexpr std::string_view Server = "173.249.46.125:60010";

} // namespace ServerDefaults

struct ServerConfig {
    std::string Pseudo;
    std::string Server; // IPv4:port of the UDP auth, NEX, and router server.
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

// Human readable problems; an empty list means the configuration can be used to go online.
std::vector<std::string> ValidateConfig(const ServerConfig& Config);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
