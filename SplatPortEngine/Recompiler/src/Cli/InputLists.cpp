#include "Cli/ManifestCmd.hpp"
#include "Utils.hpp"
#include <fstream>

namespace SplatPortEngine::Recompiler::Cli {

bool LoadAnalyzerEntries(const std::string& Path, std::set<uint32_t>& OutEntries, bool Verbose) {
    std::ifstream Stream(Path);
    if (!Stream) {
        Utils::TraceLog(Utils::LogLevel::Error, "Recompiler", "Cannot read analyzer entries %s", Path.c_str());
        return false;
    }
    for (std::string Line; std::getline(Stream, Line);) {
        const auto At = Line.rfind(" at ");
        const std::string Hex = At == std::string::npos ? Line : Line.substr(At + 4);
        if (Hex.empty() || Hex[0] == '#') continue;
        try {
            OutEntries.insert(static_cast<uint32_t>(std::stoul(Hex, nullptr, 16)));
        } catch (...) {}
    }
    if (Verbose)
        Utils::TraceLog(Utils::LogLevel::Info, "Recompiler", "Loaded %zu analyzer entries for corroboration",
                        OutEntries.size());
    return true;
}

bool LoadExtraHooks(const std::string& Path, std::set<uint32_t>& OutHooked) {
    std::ifstream Stream(Path);
    if (!Stream) {
        Utils::TraceLog(Utils::LogLevel::Error, "Recompiler", "Cannot read hooks %s", Path.c_str());
        return false;
    }
    for (std::string Line; std::getline(Stream, Line);) {
        const auto Hex = Line.substr(0, Line.find_first_of("# \t\r"));
        if (Hex.empty()) continue;
        try {
            OutHooked.insert(static_cast<uint32_t>(std::stoul(Hex, nullptr, 16)));
        } catch (...) {
            Utils::TraceLog(Utils::LogLevel::Error, "Recompiler", "Invalid hook address: %s", Line.c_str());
            return false;
        }
    }
    return true;
}

} // namespace SplatPortEngine::Recompiler::Cli
