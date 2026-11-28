#include "Core/Paths.hpp"
#include "Utils.hpp"

#include <cstdlib>
#include <cstring>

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
#if defined(_WIN32)
    wchar_t Buf[1024]{};
    const DWORD N = GetModuleFileNameW(nullptr, Buf, 1024);
    if (N > 0 && N < 1024) return std::filesystem::path(Buf).parent_path();
#else
    char Buf[4096]{};
    const ssize_t N = readlink("/proc/self/exe", Buf, sizeof(Buf) - 1);
    if (N > 0) {
        Buf[N] = '\0';
        return std::filesystem::path(Buf).parent_path();
    }
#endif
    return std::filesystem::current_path();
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
    if (const char* Env = std::getenv("SPLATPORT_MODS_DIR"); Env && *Env) return std::filesystem::path(Env);
    if (const char* Legacy = std::getenv("RBREW_MODS_DIR"); Legacy && *Legacy) return std::filesystem::path(Legacy);
    return ExeDirectory() / "mods";
}

std::filesystem::path ResolveContentRoot() {
    if (const char* Env = std::getenv("SPLATPORT_CONTENT_DIR"); Env && *Env) return std::filesystem::path(Env);
    if (const char* Legacy = std::getenv("RBREW_CONTENT_DIR"); Legacy && *Legacy) return std::filesystem::path(Legacy);
    std::error_code Ec;
    for (const auto& Candidate : {ExeDirectory() / "content", ExeDirectory() / "Game" / "content",
                                  std::filesystem::path("content"), std::filesystem::path("Game/content")}) {
        if (std::filesystem::exists(Candidate, Ec)) return Candidate;
    }
    return ExeDirectory() / "content";
}

std::filesystem::path ResolveSaveRoot() {
    if (const char* Env = std::getenv("SPLATPORT_SAVE_DIR"); Env && *Env) return std::filesystem::path(Env);
    if (const char* Legacy = std::getenv("RBREW_SAVE_DIR"); Legacy && *Legacy) return std::filesystem::path(Legacy);
    return ExeDirectory() / "save";
}

} // namespace SplatPortEngine::Runtime
