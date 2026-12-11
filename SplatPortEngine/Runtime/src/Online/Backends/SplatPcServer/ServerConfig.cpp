#include "Online/Backends/SplatPcServer/ServerConfig.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <charconv>
#include <fstream>
#include <regex>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace ConfigDetail {

std::string Pick(const SettingMap& File, const char* EnvName, const char* Key, std::string_view Default) {
    if (const std::string Env = Utils::GetEnv(EnvName); !Env.empty()) return Env;
    if (const auto It = File.find(Key); It != File.end()) return It->second;
    return std::string(Default);
}

std::string PickPseudo(const SettingMap& File) {
    std::string Pseudo = Pick(File, "SPLATPORT_PSEUDO", "pseudo", "");
    if (Pseudo.empty()) Pseudo = Pick(File, "SPLATPORT_PLAYER_NAME", "player_name", "");
    return Pseudo == "default" ? std::string() : Pseudo;
}

} // namespace ConfigDetail

bool ParseServerAddress(const std::string& Text, ServerAddress& Out) {
    const size_t Colon = Text.rfind(':');
    if (Colon == std::string::npos || Colon == 0 || Colon + 1 == Text.size()) return false;

    const std::string Host = Text.substr(0, Colon);
    if (!Utils::IsValidIpv4(Host)) return false;

    unsigned Port = 0;
    const auto Result = std::from_chars(Text.data() + Colon + 1, Text.data() + Text.size(), Port);
    if (Result.ec != std::errc{} || Result.ptr != Text.data() + Text.size() || Port == 0 || Port > 65535) return false;

    Out.Host = Host;
    Out.Port = static_cast<uint16_t>(Port);
    return true;
}

bool IsValidPseudo(const std::string& Pseudo) {
    static const std::regex PseudoRegex(R"(^[A-Za-z0-9 _.\-]{2,10}$)");
    return std::regex_match(Pseudo, PseudoRegex);
}

ServerConfig LoadServerConfig(const std::filesystem::path& SettingsPath) {
    SettingMap File;
    if (!SettingsPath.empty()) {
        std::ifstream In(SettingsPath, std::ios::binary);
        if (In) File = ParseSettingsStream(In);
    }

    ServerConfig Config;
    Config.Pseudo = ConfigDetail::PickPseudo(File);
    Config.Server = ConfigDetail::Pick(File, "SPLATPORT_ONLINE_SERVER", "online_server", ServerDefaults::Server);
    Config.RegisterUrl =
        ConfigDetail::Pick(File, "SPLATPORT_ONLINE_REGISTER", "online_register", ServerDefaults::RegisterUrl);
    Config.RegisterToken = ConfigDetail::Pick(File, "SPLATPORT_ONLINE_REGISTER_TOKEN", "online_register_token", "");
    Config.Nncs1 = ConfigDetail::Pick(File, "SPLATPORT_ONLINE_NNCS1", "online_nncs1", "");
    Config.Nncs2 = ConfigDetail::Pick(File, "SPLATPORT_ONLINE_NNCS2", "online_nncs2", "");
    return Config;
}

bool SaveServerConfig(const ServerConfig& Config, const std::filesystem::path& SettingsPath) {
    if (SettingsPath.empty()) return false;

    SettingMap Updates{{"online_server", Config.Server},
                       {"online_register", Config.RegisterUrl},
                       {"online_register_token", Config.RegisterToken},
                       {"pseudo", Config.Pseudo},
                       {"player_name", Config.Pseudo},
                       {"online_nncs1", Config.Nncs1},
                       {"online_nncs2", Config.Nncs2}};
    return UpdateSettingsFile(Updates, SettingsPath);
}

ServerConfig WithResolvedNncs(ServerConfig Config) {
    if (Config.Nncs1.empty() && Config.Nncs2.empty()) return Config;

    ServerAddress Address;
    if (!ParseServerAddress(Config.Server, Address)) return Config;

    const bool Loopback = Address.Host == "127.0.0.1";
    if (Config.Nncs1.empty()) Config.Nncs1 = Address.Host;
    if (Config.Nncs2.empty()) Config.Nncs2 = Loopback ? "127.0.0.2" : Address.Host;
    return Config;
}

std::vector<std::string> ValidateConfig(const ServerConfig& Config) {
    std::vector<std::string> Problems;
    ServerAddress Address;

    if (!IsValidPseudo(Config.Pseudo))
        Problems.push_back("Pseudo must be 2 to 10 characters (letters, digits, space, _ - .).");
    if (!ParseServerAddress(Config.Server, Address)) Problems.push_back("Server must be IPv4:port.");
    if (!Config.RegisterUrl.empty() && !Utils::IsValidUrl(Config.RegisterUrl))
        Problems.push_back("Register URL must be https:// (or http:// on loopback).");
    if (!Config.Nncs1.empty() && !Utils::IsValidIpv4(Config.Nncs1))
        Problems.push_back("NNCS1 must be an IPv4 address.");
    if (!Config.Nncs2.empty() && !Utils::IsValidIpv4(Config.Nncs2))
        Problems.push_back("NNCS2 must be an IPv4 address.");
    return Problems;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
