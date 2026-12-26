#include "ModRenderBridge.hpp"
#include "Mods/ModLoader.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Paths.hpp"
#include "Core/Reservations.hpp"
#include "Gx2/RenderApi.hpp"
#include "Mods/ModHookState.hpp"
#include "Mods/ModNativeState.hpp"
#include "Online/OnlineManager.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace SplatPortEngine::Runtime::Mods {

namespace ModDetail {

static std::mutex& ToggleMutex() {
    static std::mutex M;
    return M;
}
static std::string& ModsDirCache() {
    static std::string S;
    return S;
}
static bool& RuntimeInitializedFlag() {
    static bool Ready = false;
    return Ready;
}
static int (*&SceneProvider())() {
    static int (*Fn)() = nullptr;
    return Fn;
}
static std::unordered_set<std::string>& PendingTeardowns() {
    static std::unordered_set<std::string> S;
    return S;
}
struct PendingDeletion {
    std::string Id;
    std::string Path;
};
static std::vector<PendingDeletion>& PendingDeletions() {
    static std::vector<PendingDeletion> V;
    return V;
}
static std::string& LastAsyncModError() {
    static std::string Err;
    return Err;
}
bool IsModDeletionPendingLocked(const std::string& ModId, const std::filesystem::path& FilePath) {
    for (const auto& P : PendingDeletions()) {
        if (!ModId.empty() && P.Id == ModId) return true;
        if (!FilePath.empty()) {
            std::error_code Ec;
            if (P.Path == FilePath.string() ||
                (!P.Path.empty() && std::filesystem::equivalent(std::filesystem::path(P.Path), FilePath, Ec))) {
                return true;
            }
        }
    }
    return false;
}

static void EnsureModsDirInitializedLocked() {
    if (ModsDirCache().empty()) ModsDirCache() = ResolveModsDirectory().string();
}

static std::filesystem::path ModsStateFilePathLocked() {
    EnsureModsDirInitializedLocked();
    return std::filesystem::path(ModsDirCache()) / "mods_state.ini";
}

static void LoadDisabledModsLocked() {
    DisabledModIds().clear();
    const std::filesystem::path StatePath = ModsStateFilePathLocked();
    std::ifstream In(StatePath);
    if (!In.is_open()) return;
    std::string Line;
    while (std::getline(In, Line)) {
        Line = Utils::Trim(Line);
        if (Line.empty() || Line[0] == '#' || Line[0] == ';' || Line[0] == '[') continue;
        const size_t Eq = Line.find('=');
        if (Eq == std::string::npos) continue;
        const std::string Id = Utils::Trim(std::string_view(Line).substr(0, Eq));
        const std::string Val = Utils::ToLower(Utils::Trim(std::string_view(Line).substr(Eq + 1)));
        if (!Id.empty() && (Val == "0" || Val == "false" || Val == "off" || Val == "disabled")) {
            DisabledModIds().insert(Id);
        }
    }
}

static void SaveDisabledModsLocked() {
    const std::filesystem::path StatePath = ModsStateFilePathLocked();
    std::string Content = "# SplatPC mod state (0 = disabled)\n[mods]\n";
    std::vector<std::string> SortedIds(DisabledModIds().begin(), DisabledModIds().end());
    std::sort(SortedIds.begin(), SortedIds.end());
    for (const auto& Id : SortedIds) Content += Id + "=0\n";
    if (!Utils::WriteFileAtomic(StatePath, Content)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Failed to save mod state to '%s'",
                        StatePath.string().c_str());
    }
}

static bool CleanupModHooksAndExtensions(const std::string& ModId) {
    if (ModId.empty()) return false;
    {
        std::lock_guard Lock(HookMutex());
        RemoveGuestHooksByOwnerLocked(ModId);
        RemoveNativeHooksByOwnerLocked(ModId);
    }
    return ResetExtensionsByOwner(ModId);
}

static bool RemoveModFile(const std::string& ModId, const std::string& ModPath, std::string* OutError) {
    std::error_code Ec;
    const std::filesystem::path FilePath(ModPath);
    if (!std::filesystem::remove(FilePath, Ec) && std::filesystem::exists(FilePath, Ec)) {
        if (OutError) *OutError = Ec ? Ec.message() : "Failed to delete mod file";
        Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Unloaded mod '%s' but could not delete '%s': %s",
                        ModId.c_str(), ModPath.c_str(), Ec.message().c_str());
        return false;
    }
    return true;
}

static bool ExtractModForDeletion(const std::string& ModId, bool& OutWasInit, SplatModShutdownFn& OutShutdown,
                                  void*& OutLibHandle, std::string& OutModPath, bool& OutBusy) {
    OutBusy = false;
    std::lock_guard Lock(ModMutex());
    if (PendingTeardowns().contains(ModId) || IsModDeletionPendingLocked(ModId, {})) {
        OutBusy = true;
        return false;
    }
    for (size_t I = 0; I < LoadedMods().size(); ++I) {
        if (LoadedMods()[I].Id == ModId) {
            OutWasInit = LoadedMods()[I].Initialized;
            OutShutdown = LoadedMods()[I].Shutdown;
            OutLibHandle = LoadedMods()[I].LibHandle;
            OutModPath = LoadedMods()[I].Path;
            LoadedMods().erase(LoadedMods().begin() + ptrdiff_t(I));
            DisabledModIds().erase(ModId);
            SaveDisabledModsLocked();
            return true;
        }
    }
    return false;
}

static bool TryStageForDeferredDelete(const std::filesystem::path& OrigPath, std::filesystem::path& OutDeletePath,
                                      uint64_t& OutSize, std::filesystem::file_time_type& OutMtime, bool& OutRenamed) {
    static std::atomic<uint64_t> TombstoneSeq{1};
    const uint64_t Seq = TombstoneSeq.fetch_add(1u, std::memory_order_relaxed);
    const std::filesystem::path TombstonePath =
        OrigPath.parent_path() / (OrigPath.filename().string() + ".deleting." + std::to_string(Seq));
    std::error_code Ec;
    std::filesystem::rename(OrigPath, TombstonePath, Ec);
    if (!Ec) {
        OutDeletePath = TombstonePath;
        OutRenamed = true;
        return true;
    }
    OutDeletePath = OrigPath;
    OutRenamed = false;
    OutSize = std::filesystem::file_size(OrigPath, Ec);
    OutMtime = std::filesystem::last_write_time(OrigPath, Ec);
    return !Ec;
}

static bool MatchesOriginalBinary(const std::filesystem::path& Path, uint64_t ExpectedSize,
                                  std::filesystem::file_time_type ExpectedMtime) {
    std::error_code Ec;
    if (!std::filesystem::exists(Path, Ec)) return false;
    const uint64_t CurSize = std::filesystem::file_size(Path, Ec);
    if (Ec || CurSize != ExpectedSize) return false;
    const auto CurMtime = std::filesystem::last_write_time(Path, Ec);
    return !Ec && CurMtime == ExpectedMtime;
}

static void FinishDeferredDelete(SplatModShutdownFn ShutdownFn, void* LibHandle, const std::string& ModId,
                                 const std::string& OrigPathStr, const std::filesystem::path& DeletePath, bool Renamed,
                                 uint64_t ExpectedSize, std::filesystem::file_time_type ExpectedMtime) {
    if (ShutdownFn) {
        ActiveModScope Scope(ModId);
        ShutdownFn();
    }
    CloseLib(LibHandle);
    std::string RmErr;
    bool Removed = true;
    if (Renamed || MatchesOriginalBinary(DeletePath, ExpectedSize, ExpectedMtime)) {
        Removed = RemoveModFile(ModId, DeletePath.string(), &RmErr);
        if (!Removed && Renamed) {
            std::error_code Ec;
            const std::filesystem::path OrigPath(OrigPathStr);
            if (!std::filesystem::exists(OrigPath, Ec)) std::filesystem::rename(DeletePath, OrigPath, Ec);
        }
    } else {
        Utils::TraceLog(Utils::LogLevel::Info, "mods",
                        "Skipped deferred removal of '%s' because file was replaced before teardown",
                        OrigPathStr.c_str());
    }
    std::lock_guard Lock(ModMutex());
    std::erase_if(PendingDeletions(), [&](const PendingDeletion& P) { return P.Id == ModId && P.Path == OrigPathStr; });
    if (!Removed) {
        LastAsyncModError() = ModId + ": " + (RmErr.empty() ? "Failed to delete mod file" : RmErr);
        DisabledModIds().insert(ModId);
        SaveDisabledModsLocked();
    }
}

static void HostLog(SplatModLogLevel Level, const char* Tag, const char* Fmt, ...) {
    char Buf[2048];
    va_list Ap;
    va_start(Ap, Fmt);
    const int N = std::vsnprintf(Buf, sizeof(Buf), Fmt ? Fmt : "", Ap);
    va_end(Ap);
    if (N < 0) return;
    size_t Len = std::min<size_t>(size_t(N), sizeof(Buf) - 1);
    while (Len > 0 && (Buf[Len - 1] == '\n' || Buf[Len - 1] == '\r')) Buf[--Len] = '\0';
    Utils::LogLevel Lv = Utils::LogLevel::Info;
    if (Level == SPLATMOD_LOG_WARN)
        Lv = Utils::LogLevel::Warning;
    else if (Level == SPLATMOD_LOG_ERROR)
        Lv = Utils::LogLevel::Error;
    else if (Level == SPLATMOD_LOG_DEBUG)
        Lv = Utils::LogLevel::Debug;
    Utils::Logger::WriteLine(Lv, (Tag && *Tag) ? Tag : "mod", Buf);
}

static const char* HostModsDir() {
    std::lock_guard Lock(ModMutex());
    EnsureModsDirInitializedLocked();
    return ModsDirCache().c_str();
}

static int ApiActiveSceneType(uint8_t* Mem, int* OutSceneId) {
    if (Mem) return ControlDefaults::ActiveSceneType(Mem, OutSceneId);
    return SceneProvider() ? SceneProvider()() : 0;
}
static bool ApiMemoryAccessible(const uint8_t* Mem, uint32_t Addr, uint64_t Size) {
    return MemoryAccessible(Mem, Addr, Size);
}
static void ApiWriteMemory(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
    if (!MemoryAccessible(Mem, Addr, Size) || (!Bytes && Size > 0)) return;
    WriteMemory(Mem, Addr, Bytes, Size);
}
static bool ApiIsOnlineMode() {
    return Online::OnlineManager::IsOnline();
}

static SplatModEarlyHost EarlyHostInstance = {SPLATMOD_ABI_VERSION, sizeof(SplatModEarlyHost), 0u, &HostLog,
                                              &HostModsDir};
static SplatModHost HostInstance = {
    SPLATMOD_ABI_VERSION,
    sizeof(SplatModHost),
    0u,
    &HostLog,
    &HostModsDir,
    &ApiHookGuest,
    &ApiUnhookGuest,
    &ApiHookNative,
    &ApiUnhookNative,
    &ApiCallGuest,
    &ApiActiveSceneType,
    &ApiMemoryAccessible,
    &ApiWriteMemory,
    &ApiIsOnlineMode,
    &ApiSetMenuPage,
    &ApiAddVpadHook,
    &ApiAddKpadProvider,
    &ApiAddAudioTap,
    &ApiSetFrameCapture,
    &ApiAddFrameSwapHook,
    &ApiAddSdlEventHook,
    &ApiSetRenderHook,
    &ApiUnhookExtension,
    &ApiSetDualViewActive,
    &ApiSetSuppressCinemaHud,
    &ApiSetRelativeMouseInGamepad,
    &ApiSetWindowTitle,
    &ApiRequestScreenMode,
    &ApiCurrentScreenMode,
    &ApiRequestPhoto,
    &ApiRequestQuit,
    &ApiOpenMenuPage,
    &ApiCloseMenu,
};

} // namespace ModDetail

void SetSceneTypeProvider(int (*Provider)()) {
    ModDetail::SceneProvider() = Provider;
}
int GetActiveSceneType() {
    return ModDetail::SceneProvider() ? ModDetail::SceneProvider()() : 0;
}

int LoadAndEarlyInit(int Argc, char** Argv, uint32_t GameRevision) {
    if (Utils::GetEnvFlag("SPLATPORT_NO_MODS", false)) return -1;
    std::vector<std::filesystem::path> Files;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        ModDetail::EnsureModsDirInitializedLocked();
        ModDetail::LoadDisabledModsLocked();
        ModDetail::EarlyHostInstance.game_revision = GameRevision;
        ModDetail::HostInstance.game_revision = GameRevision;
        const std::filesystem::path Dir(ModDetail::ModsDirCache());
        std::error_code Ec;
        if (std::filesystem::exists(Dir, Ec) && std::filesystem::is_directory(Dir, Ec)) {
#if defined(_WIN32)
            constexpr const char* Ext = ".dll";
#else
            constexpr const char* Ext = ".so";
#endif
            for (const auto& E : std::filesystem::directory_iterator(Dir, Ec)) {
                if (E.is_regular_file(Ec) && E.path().extension() == Ext) Files.push_back(E.path());
            }
            std::sort(Files.begin(), Files.end());
        }
    }
    std::vector<std::pair<std::string, SplatModEarlyInitFn>> Early;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        for (const auto& P : Files) {
            ModDetail::LoadedMod* Mod = nullptr;
            if (ModDetail::TryLoadModLocked(P, Mod) && Mod && Mod->Enabled && Mod->EarlyInit) {
                Early.emplace_back(Mod->Id, Mod->EarlyInit);
            } else if (Mod && !Mod->Enabled) {
                Utils::TraceLog(Utils::LogLevel::Info, "mods", "Mod '%s' (%s) is disabled in mods_state.ini",
                                Mod->Name.c_str(), Mod->Id.c_str());
            }
        }
    }
    for (const auto& [Id, Fn] : Early) {
        ModDetail::ActiveModScope Scope(Id);
        const int Code = Fn(&ModDetail::EarlyHostInstance, Argc, Argv);
        if (Code >= 0) return Code;
    }
    return -1;
}

void InitMods(CPUState* Cpu) {
    {
        std::lock_guard Lock(ModDetail::HookMutex());
        ModDetail::DispatchCpuPtr() = Cpu;
    }
    struct PendingInit {
        size_t Index;
        std::string Id;
        SplatModInitFn Fn;
    };
    std::vector<PendingInit> Pending;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        ModDetail::RuntimeInitializedFlag() = true;
        for (size_t I = 0; I < ModDetail::LoadedMods().size(); ++I) {
            const auto& M = ModDetail::LoadedMods()[I];
            if (M.Enabled && !M.Initialized && M.Init) Pending.push_back({I, M.Id, M.Init});
        }
    }
    for (const auto& Item : Pending) {
        bool Ok = false;
        {
            ModDetail::ActiveModScope Scope(Item.Id);
            Ok = Item.Fn(&ModDetail::HostInstance);
        }
        if (Ok) {
            std::lock_guard Lock(ModDetail::ModMutex());
            if (Item.Index < ModDetail::LoadedMods().size() && ModDetail::LoadedMods()[Item.Index].Id == Item.Id) {
                ModDetail::LoadedMods()[Item.Index].Initialized = true;
            }
        } else {
            ModDetail::CleanupModHooksAndExtensions(Item.Id);
            Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Mod '%s' returned false from splatmod_init",
                            Item.Id.c_str());
        }
    }
}

void ShutdownMods() {
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        ModDetail::RuntimeInitializedFlag() = false;
    }
    std::vector<std::pair<std::string, SplatModShutdownFn>> ToShutdown;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        for (size_t I = ModDetail::LoadedMods().size(); I > 0; --I) {
            auto& M = ModDetail::LoadedMods()[I - 1];
            if (M.Initialized && M.Shutdown) ToShutdown.emplace_back(M.Id, M.Shutdown);
            M.Initialized = false;
        }
    }
    for (const auto& [Id, Fn] : ToShutdown) {
        ModDetail::ActiveModScope Scope(Id);
        Fn();
    }
    {
        std::lock_guard Lock(ModDetail::HookMutex());
        ModDetail::ResetAllGuestHooksLocked();
        ModDetail::ResetAllNativeHooksLocked();
        ModDetail::DispatchCpuPtr() = nullptr;
    }
    ModDetail::ResetAllExtensions();
    std::vector<void*> Libs;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        for (size_t I = ModDetail::LoadedMods().size(); I > 0; --I)
            Libs.push_back(ModDetail::LoadedMods()[I - 1].LibHandle);
        ModDetail::LoadedMods().clear();
    }
    for (void* Lib : Libs) ModDetail::CloseLib(Lib);
}

bool LoadModFromPath(const char* Path, uint32_t GameRevision) {
    if (!Path || !*Path) return false;
    SplatModInitFn InitFn = nullptr;
    std::string Id;
    bool Enabled = true;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        ModDetail::EnsureModsDirInitializedLocked();
        ModDetail::LoadDisabledModsLocked();
        ModDetail::EarlyHostInstance.game_revision = GameRevision;
        ModDetail::HostInstance.game_revision = GameRevision;
        ModDetail::RuntimeInitializedFlag() = true;
        ModDetail::LoadedMod* Mod = nullptr;
        if (!ModDetail::TryLoadModLocked(Path, Mod) || !Mod) return false;
        InitFn = Mod->Init;
        Id = Mod->Id;
        Enabled = Mod->Enabled;
    }
    if (!Enabled) return true;
    if (!InitFn) return false;
    bool Ok = false;
    {
        ModDetail::ActiveModScope Scope(Id);
        Ok = InitFn(&ModDetail::HostInstance);
    }
    if (Ok) {
        std::lock_guard Lock(ModDetail::ModMutex());
        for (auto& M : ModDetail::LoadedMods()) {
            if (M.Id == Id) {
                M.Initialized = true;
                break;
            }
        }
        return true;
    }
    ModDetail::CleanupModHooksAndExtensions(Id);
    return false;
}

void SetModsDirForTest(const char* Dir) {
    std::lock_guard Lock(ModDetail::ModMutex());
    ModDetail::ModsDirCache() = Dir ? Dir : "";
    ModDetail::DisabledModIds().clear();
}

void UnloadModsForTest() {
    ShutdownMods();
    std::lock_guard Lock(ModDetail::ModMutex());
    ModDetail::DisabledModIds().clear();
    ModDetail::ModsDirCache().clear();
}

bool IsModEnabled(const std::string& ModId) {
    std::lock_guard Lock(ModDetail::ModMutex());
    for (const auto& M : ModDetail::LoadedMods()) {
        if (M.Id == ModId) return M.Enabled;
    }
    return false;
}

bool SetModEnabled(const std::string& ModId, bool Enabled, std::string* OutError) {
    if (OutError) OutError->clear();
    std::lock_guard ToggleLock(ModDetail::ToggleMutex());

    if (!Enabled) {
        bool Found = false;
        bool WasInit = false;
        SplatModShutdownFn ShutdownFn = nullptr;
        {
            std::lock_guard Lock(ModDetail::ModMutex());
            for (auto& M : ModDetail::LoadedMods()) {
                if (M.Id == ModId) {
                    Found = true;
                    M.Enabled = false;
                    WasInit = M.Initialized;
                    M.Initialized = false;
                    ShutdownFn = M.Shutdown;
                    ModDetail::DisabledModIds().insert(ModId);
                    ModDetail::SaveDisabledModsLocked();
                    break;
                }
            }
        }
        if (!Found) {
            if (OutError) *OutError = "Mod not found";
            return false;
        }
        if (WasInit) {
            const bool HadRenderHooks = ModDetail::CleanupModHooksAndExtensions(ModId);
            if (ShutdownFn) {
                if (HadRenderHooks) {
                    {
                        std::lock_guard Lock(ModDetail::ModMutex());
                        ModDetail::PendingTeardowns().insert(ModId);
                    }
                    if (!Renderer::ModRenderBridge::DeferAfterCurrentGpuWork([ModId, ShutdownFn]() {
                            {
                                ModDetail::ActiveModScope Scope(ModId);
                                ShutdownFn();
                            }
                            std::lock_guard Lock(ModDetail::ModMutex());
                            ModDetail::PendingTeardowns().erase(ModId);
                        })) {
                        {
                            ModDetail::ActiveModScope Scope(ModId);
                            ShutdownFn();
                        }
                        std::lock_guard Lock(ModDetail::ModMutex());
                        ModDetail::PendingTeardowns().erase(ModId);
                    }
                } else {
                    ModDetail::ActiveModScope Scope(ModId);
                    ShutdownFn();
                }
            }
        }
        Utils::TraceLog(Utils::LogLevel::Info, "mods", "Disabled mod '%s'", ModId.c_str());
        return true;
    }

    bool Found = false;
    bool RuntimeReady = false;
    bool AlreadyInit = false;
    bool TeardownPending = false;
    SplatModInitFn InitFn = nullptr;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        RuntimeReady = ModDetail::RuntimeInitializedFlag();
        TeardownPending = ModDetail::PendingTeardowns().contains(ModId);
        for (auto& M : ModDetail::LoadedMods()) {
            if (M.Id == ModId) {
                Found = true;
                AlreadyInit = M.Initialized;
                InitFn = M.Init;
                if (!TeardownPending && (!RuntimeReady || AlreadyInit)) {
                    M.Enabled = true;
                    ModDetail::DisabledModIds().erase(ModId);
                    ModDetail::SaveDisabledModsLocked();
                }
                break;
            }
        }
    }
    if (!Found) {
        if (OutError) *OutError = "Mod not found";
        return false;
    }
    if (TeardownPending) {
        if (OutError) *OutError = "Mod is still shutting down; try again";
        return false;
    }
    if (!RuntimeReady || AlreadyInit) return true;
    if (!InitFn) {
        if (OutError) *OutError = "Mod has no init entry point";
        return false;
    }

    bool Ok = false;
    {
        ModDetail::ActiveModScope Scope(ModId);
        Ok = InitFn(&ModDetail::HostInstance);
    }
    if (!Ok) {
        ModDetail::CleanupModHooksAndExtensions(ModId);
        if (OutError) *OutError = "Mod failed to initialize";
        return false;
    }

    {
        std::lock_guard Lock(ModDetail::ModMutex());
        for (auto& M : ModDetail::LoadedMods()) {
            if (M.Id == ModId) {
                M.Enabled = true;
                M.Initialized = true;
                ModDetail::DisabledModIds().erase(ModId);
                ModDetail::SaveDisabledModsLocked();
                break;
            }
        }
    }
    Utils::TraceLog(Utils::LogLevel::Info, "mods", "Enabled mod '%s'", ModId.c_str());
    return true;
}

std::string ConsumeLastModError() {
    std::lock_guard Lock(ModDetail::ModMutex());
    std::string Out = std::move(ModDetail::LastAsyncModError());
    ModDetail::LastAsyncModError().clear();
    return Out;
}

bool DeleteMod(const std::string& ModId, std::string* OutError) {
    if (OutError) OutError->clear();
    std::lock_guard ToggleLock(ModDetail::ToggleMutex());

    bool WasInit = false;
    bool Busy = false;
    SplatModShutdownFn ShutdownFn = nullptr;
    void* LibHandle = nullptr;
    std::string ModPath;
    if (!ModDetail::ExtractModForDeletion(ModId, WasInit, ShutdownFn, LibHandle, ModPath, Busy)) {
        if (OutError) *OutError = Busy ? "Mod is still shutting down; try again" : "Mod not found";
        return false;
    }
    std::filesystem::path DeletePath(ModPath);
    if (WasInit) {
        const bool HadRenderHooks = ModDetail::CleanupModHooksAndExtensions(ModId);
        if (HadRenderHooks) {
            std::filesystem::path StagedPath;
            uint64_t ExpectedSize = 0u;
            std::filesystem::file_time_type ExpectedMtime{};
            bool Renamed = false;
            ModDetail::TryStageForDeferredDelete(DeletePath, StagedPath, ExpectedSize, ExpectedMtime, Renamed);
            {
                std::lock_guard Lock(ModDetail::ModMutex());
                ModDetail::PendingDeletions().push_back({ModId, ModPath});
            }
            auto Teardown = [ShutdownFn, LibHandle, ModId, ModPath, StagedPath, Renamed, ExpectedSize,
                             ExpectedMtime]() {
                ModDetail::FinishDeferredDelete(ShutdownFn, LibHandle, ModId, ModPath, StagedPath, Renamed,
                                                ExpectedSize, ExpectedMtime);
            };
            if (Renderer::ModRenderBridge::DeferAfterCurrentGpuWork(Teardown)) {
                Utils::TraceLog(Utils::LogLevel::Info, "mods", "Scheduled deferred deletion of mod '%s' (%s)",
                                ModId.c_str(), ModPath.c_str());
                return true;
            }
            DeletePath = StagedPath;
            std::lock_guard Lock(ModDetail::ModMutex());
            std::erase_if(ModDetail::PendingDeletions(),
                          [&](const ModDetail::PendingDeletion& P) { return P.Id == ModId && P.Path == ModPath; });
        }
        if (ShutdownFn) {
            ModDetail::ActiveModScope Scope(ModId);
            ShutdownFn();
        }
    }
    ModDetail::CloseLib(LibHandle);
    if (!ModDetail::RemoveModFile(ModId, DeletePath.string(), OutError)) return false;
    Utils::TraceLog(Utils::LogLevel::Info, "mods", "Deleted mod '%s' (%s)", ModId.c_str(), ModPath.c_str());
    return true;
}

size_t RescanMods() {
    std::lock_guard ToggleLock(ModDetail::ToggleMutex());

    struct PendingRescan {
        std::string Id;
        SplatModInitFn Init;
    };
    std::vector<PendingRescan> PendingInit;
    size_t AddedCount = 0;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        ModDetail::EnsureModsDirInitializedLocked();
        ModDetail::LoadDisabledModsLocked();
        const bool RuntimeReady = ModDetail::RuntimeInitializedFlag();
        const std::filesystem::path ModsDir(ModDetail::ModsDirCache());
        std::error_code Ec;
        if (!std::filesystem::exists(ModsDir, Ec) || !std::filesystem::is_directory(ModsDir, Ec)) return 0;

        std::vector<std::filesystem::path> CandidateFiles;
#if defined(_WIN32)
        constexpr const char* Ext = ".dll";
#else
        constexpr const char* Ext = ".so";
#endif
        for (const auto& Entry : std::filesystem::directory_iterator(ModsDir, Ec)) {
            if (!Entry.is_regular_file(Ec)) continue;
            if (Entry.path().extension() == Ext) CandidateFiles.push_back(Entry.path());
        }
        std::sort(CandidateFiles.begin(), CandidateFiles.end(),
                  [](const auto& A, const auto& B) { return A.filename() < B.filename(); });

        for (const auto& FilePath : CandidateFiles) {
            bool AlreadyLoaded = false;
            for (const auto& Existing : ModDetail::LoadedMods()) {
                std::error_code EqEc;
                if (Existing.Path == FilePath.string() ||
                    std::filesystem::equivalent(std::filesystem::path(Existing.Path), FilePath, EqEc)) {
                    AlreadyLoaded = true;
                    break;
                }
            }
            if (AlreadyLoaded || ModDetail::IsModDeletionPendingLocked({}, FilePath)) continue;
            ModDetail::LoadedMod* Mod = nullptr;
            if (ModDetail::TryLoadModLocked(FilePath, Mod) && Mod) {
                ++AddedCount;
                if (RuntimeReady && Mod->Enabled && Mod->Init) PendingInit.push_back({Mod->Id, Mod->Init});
            }
        }
    }
    for (const auto& Item : PendingInit) {
        bool Ok = false;
        {
            ModDetail::ActiveModScope Scope(Item.Id);
            Ok = Item.Init(&ModDetail::HostInstance);
        }
        if (Ok) {
            std::lock_guard Lock(ModDetail::ModMutex());
            for (auto& M : ModDetail::LoadedMods()) {
                if (M.Id == Item.Id) {
                    M.Initialized = true;
                    break;
                }
            }
        } else {
            ModDetail::CleanupModHooksAndExtensions(Item.Id);
            Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Newly rescanned mod '%s' failed to initialize",
                            Item.Id.c_str());
        }
    }
    return AddedCount;
}

const SplatModHost* HostApi() {
    return &ModDetail::HostInstance;
}

} // namespace SplatPortEngine::Runtime::Mods
