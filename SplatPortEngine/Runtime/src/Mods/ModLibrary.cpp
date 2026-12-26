#include "Mods/ModHookState.hpp"
#include "Mods/ModLoader.hpp"
#include "Mods/ModNativeState.hpp"
#include "Utils.hpp"

#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace SplatPortEngine::Runtime::Mods {
namespace ModDetail {

std::mutex& ModMutex() {
    static std::mutex M;
    return M;
}
std::vector<LoadedMod>& LoadedMods() {
    static std::vector<LoadedMod> V;
    return V;
}
std::unordered_set<std::string>& DisabledModIds() {
    static std::unordered_set<std::string> S;
    return S;
}

void* OpenLib(const std::filesystem::path& FilePath) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(LoadLibraryExW(FilePath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
#else
    return dlopen(FilePath.string().c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}

void* LookupSym(void* Lib, const char* Name) {
    if (!Lib || !Name) return nullptr;
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(Lib), Name));
#else
    return dlsym(Lib, Name);
#endif
}

void CloseLib(void* Lib) {
    if (!Lib) return;
#if defined(_WIN32)
    FreeLibrary(reinterpret_cast<HMODULE>(Lib));
#else
    dlclose(Lib);
#endif
}

bool TryLoadModLocked(const std::filesystem::path& FilePath, LoadedMod*& OutMod) {
    OutMod = nullptr;
    if (IsModDeletionPendingLocked({}, FilePath)) return false;
    void* Lib = OpenLib(FilePath);
    if (!Lib) {
        Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Failed to load mod '%s'", FilePath.string().c_str());
        return false;
    }
    auto InfoFn = reinterpret_cast<SplatModInfoFn>(LookupSym(Lib, "splatmod_info"));
    auto InitFn = reinterpret_cast<SplatModInitFn>(LookupSym(Lib, "splatmod_init"));
    auto EarlyFn = reinterpret_cast<SplatModEarlyInitFn>(LookupSym(Lib, "splatmod_early_init"));
    auto ShutdownFn = reinterpret_cast<SplatModShutdownFn>(LookupSym(Lib, "splatmod_shutdown"));
    if (!InfoFn || !InitFn) {
        CloseLib(Lib);
        return false;
    }
    const SplatModInfo* Info = InfoFn();
    if (!Info) {
        CloseLib(Lib);
        return false;
    }
    if (Info->abi_version != SPLATMOD_ABI_VERSION) {
        Utils::TraceLog(Utils::LogLevel::Error, "mods", "Failed to load mod '%s': incompatible ABI v%u (expected v%u)",
                        FilePath.filename().string().c_str(), Info->abi_version, SPLATMOD_ABI_VERSION);
        CloseLib(Lib);
        return false;
    }
    if (!Info->id || !*Info->id || !Info->name || !*Info->name) {
        CloseLib(Lib);
        return false;
    }
    if (IsModDeletionPendingLocked(Info->id, FilePath)) {
        CloseLib(Lib);
        return false;
    }
    for (const auto& Existing : LoadedMods()) {
        if (Existing.Id == Info->id) {
            CloseLib(Lib);
            return false;
        }
    }
    const bool Enabled = (DisabledModIds().find(Info->id) == DisabledModIds().end());
    LoadedMods().push_back({Lib, FilePath.string(), Info->id, Info->name, Info->version ? Info->version : "",
                            Info->author ? Info->author : "", EarlyFn, InitFn, ShutdownFn, Enabled, false});
    OutMod = &LoadedMods().back();
    Utils::TraceLog(Utils::LogLevel::Info, "mods", "Loaded mod '%s' (%s %s)", OutMod->Name.c_str(), OutMod->Id.c_str(),
                    OutMod->Version.c_str());
    return true;
}

} // namespace ModDetail

void SetDispatchCpuForTest(CPUState* Cpu) {
    std::lock_guard Lock(ModDetail::HookMutex());
    ModDetail::DispatchCpuPtr() = Cpu;
}
bool HasMods() {
    std::lock_guard Lock(ModDetail::ModMutex());
    return !ModDetail::LoadedMods().empty();
}
std::vector<ModSummary> ListMods() {
    std::vector<ModSummary> Out;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        Out.reserve(ModDetail::LoadedMods().size());
        for (const auto& M : ModDetail::LoadedMods()) {
            const std::string FileName = std::filesystem::path(M.Path).filename().string();
            Out.push_back({M.Id, M.Name, M.Version, M.Author, FileName, M.Enabled, M.Initialized, 0u});
        }
    }

    const auto Pages = ListMenuPages();
    for (auto& M : Out) {
        for (const auto& P : Pages) {
            if (P.OwnerModId == M.Id && P.Handle != 0u) {
                M.MainPage = P.Handle;
                break;
            }
        }
    }
    return Out;
}

} // namespace SplatPortEngine::Runtime::Mods
