#include "Core/Paths.hpp"
#include "Utils.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace SplatPortEngine::Runtime {

std::filesystem::path ExeDirectory() {
    return Utils::ExeDirectory();
}

std::filesystem::path ResolveUserFile(const std::string& FileName) {
    const auto ExeFile = ExeDirectory() / FileName;
    std::error_code Ec;
    if (std::filesystem::exists(ExeFile, Ec)) return ExeFile;
    if (std::filesystem::exists(FileName, Ec)) return std::filesystem::path(FileName);
    return ExeFile;
}

std::filesystem::path ResolveSettingsPath() {
    return ResolveUserFile("settings.ini");
}

std::filesystem::path ResolveModsDirectory() {
    if (const std::string Env = Utils::GetEnv("SPLATPORT_MODS_DIR"); !Env.empty()) return std::filesystem::path(Env);
    return ExeDirectory() / "mods";
}

std::filesystem::path ResolveContentRoot() {
    if (const std::string Env = Utils::GetEnv("SPLATPORT_CONTENT_DIR"); !Env.empty()) return std::filesystem::path(Env);
    std::error_code Ec;
    for (const auto& Candidate : {ExeDirectory() / "content", ExeDirectory() / "Game" / "content",
                                  std::filesystem::path("content"), std::filesystem::path("Game/content")}) {
        if (std::filesystem::exists(Candidate, Ec)) return Candidate;
    }
    return ExeDirectory() / "content";
}

std::filesystem::path ResolveSaveRoot() {
    if (const std::string Env = Utils::GetEnv("SPLATPORT_SAVE_DIR"); !Env.empty()) return std::filesystem::path(Env);
    return ExeDirectory() / "save";
}

} // namespace SplatPortEngine::Runtime
