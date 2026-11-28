#include "Online/OnlineSettings.hpp"
#include "Core/Paths.hpp"
#include "Utils.hpp"

#include <cstdlib>
#include <fstream>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace SplatPortEngine::Runtime::Online {

SettingMap ParseSettingsStream(std::istream& In) {
    SettingMap Values;
    std::string Line;
    while (std::getline(In, Line)) {
        const std::string Trimmed = Utils::Trim(Line);
        if (Trimmed.empty() || Trimmed[0] == '#') continue;
        const size_t Eq = Trimmed.find('=');
        if (Eq == std::string::npos) continue;
        const std::string Key = Utils::Trim(Trimmed.substr(0, Eq));
        if (!Key.empty()) Values[Key] = Utils::Trim(Trimmed.substr(Eq + 1));
    }
    return Values;
}

std::filesystem::path SettingsFilePath() {
    return ResolveSettingsPath();
}

std::string ResolveSetting(const char* EnvName, const std::string& Key, const std::string& Fallback) {
    if (EnvName && *EnvName) {
        if (const char* Env = std::getenv(EnvName); Env && *Env) return Env;
    }
    std::ifstream In(SettingsFilePath());
    if (In) {
        const SettingMap File = ParseSettingsStream(In);
        if (const auto It = File.find(Key); It != File.end() && !It->second.empty()) return It->second;
    }
    return Fallback;
}

bool UpdateSettingsFile(const SettingMap& Updates, const std::filesystem::path& Path) {
    std::vector<std::string> Lines;
    std::map<std::string, bool> Seen;
    {
        std::ifstream In(Path, std::ios::binary);
        std::string Line;
        while (std::getline(In, Line)) {
            if (!Line.empty() && Line.back() == '\r') Line.pop_back();
            const std::string T = Utils::Trim(Line);
            const size_t Eq = T.find('=');
            if (!T.empty() && T[0] != '#' && Eq != std::string::npos) {
                const std::string Key = Utils::Trim(T.substr(0, Eq));
                if (const auto It = Updates.find(Key); It != Updates.end()) {
                    Lines.push_back(Key + "=" + It->second);
                    Seen[Key] = true;
                    continue;
                }
            }
            Lines.push_back(Line);
        }
    }
    for (const auto& [K, V] : Updates) {
        if (!Seen[K]) Lines.push_back(K + "=" + V);
    }
    std::error_code Ec;
    if (!Path.parent_path().empty()) std::filesystem::create_directories(Path.parent_path(), Ec);
    std::filesystem::path Tmp = Path;
#if defined(_WIN32)
    Tmp += "." + std::to_string(GetCurrentProcessId()) + ".tmp";
#else
    Tmp += "." + std::to_string(getpid()) + ".tmp";
#endif
    {
        std::ofstream Out(Tmp, std::ios::binary | std::ios::trunc);
        if (!Out) return false;
        for (const auto& L : Lines) Out << L << '\n';
        if (!Out.flush()) return false;
    }
    std::filesystem::rename(Tmp, Path, Ec);
    if (Ec) {
        std::filesystem::remove(Tmp, Ec);
        return false;
    }
    return true;
}

} // namespace SplatPortEngine::Runtime::Online
