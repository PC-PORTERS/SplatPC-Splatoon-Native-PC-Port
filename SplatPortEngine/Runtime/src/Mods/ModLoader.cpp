#include "Mods/ModLoader.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Paths.hpp"
#include "Core/Reservations.hpp"
#include "Gx2/RenderApi.hpp"
#include "Mods/ModHookState.hpp"
#include "Mods/ModNativeState.hpp"
#include "Online/OnlineIdentity.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <filesystem>

namespace SplatPortEngine::Runtime::Mods {

namespace ModDetail {

struct LoadedMod {
    void* LibHandle{nullptr};
    std::string Path, Id, Name, Version, Author;
    SplatModEarlyInitFn EarlyInit{nullptr};
    SplatModInitFn Init{nullptr};
    SplatModShutdownFn Shutdown{nullptr};
    bool Initialized{false};
};

std::mutex& ModMutex();
std::vector<LoadedMod>& LoadedMods();
void CloseLib(void* Lib);
bool TryLoadModLocked(const std::filesystem::path& FilePath, LoadedMod*& OutMod);

static std::string& ModsDirCache() {
    static std::string S;
    return S;
}
static int (*&SceneProvider())() {
    static int (*Fn)() = nullptr;
    return Fn;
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
    if (ModsDirCache().empty()) ModsDirCache() = ResolveModsDirectory().string();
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
    return Online::GetOnlineConfig().Online;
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
    &ApiAddMenuPage,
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
};

} // namespace ModDetail

void SetSceneTypeProvider(int (*Provider)()) {
    ModDetail::SceneProvider() = Provider;
}
int GetActiveSceneType() {
    return ModDetail::SceneProvider() ? ModDetail::SceneProvider()() : 0;
}

int LoadAndEarlyInit(int Argc, char** Argv, uint32_t GameRevision) {
    if (Utils::GetEnvFlag("SPLATPORT_NO_MODS", false) || Utils::GetEnvFlag("RBREW_NO_MODS", false)) return -1;
    std::vector<std::filesystem::path> Files;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        if (ModDetail::ModsDirCache().empty()) ModDetail::ModsDirCache() = ResolveModsDirectory().string();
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
            if (ModDetail::TryLoadModLocked(P, Mod) && Mod && Mod->EarlyInit)
                Early.emplace_back(Mod->Id, Mod->EarlyInit);
        }
    }
    for (const auto& [Id, Fn] : Early) {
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
    std::vector<std::pair<size_t, SplatModInitFn>> Pending;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        for (size_t I = 0; I < ModDetail::LoadedMods().size(); ++I) {
            if (!ModDetail::LoadedMods()[I].Initialized && ModDetail::LoadedMods()[I].Init)
                Pending.emplace_back(I, ModDetail::LoadedMods()[I].Init);
        }
    }
    for (const auto& [Idx, Fn] : Pending) {
        if (Fn(&ModDetail::HostInstance)) {
            std::lock_guard Lock(ModDetail::ModMutex());
            if (Idx < ModDetail::LoadedMods().size()) ModDetail::LoadedMods()[Idx].Initialized = true;
        }
    }
}

void ShutdownMods() {
    std::vector<SplatModShutdownFn> ToShutdown;
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        for (size_t I = ModDetail::LoadedMods().size(); I > 0; --I) {
            auto& M = ModDetail::LoadedMods()[I - 1];
            if (M.Initialized && M.Shutdown) ToShutdown.push_back(M.Shutdown);
            M.Initialized = false;
        }
    }
    for (auto Fn : ToShutdown) Fn();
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
    {
        std::lock_guard Lock(ModDetail::ModMutex());
        ModDetail::EarlyHostInstance.game_revision = GameRevision;
        ModDetail::HostInstance.game_revision = GameRevision;
        ModDetail::LoadedMod* Mod = nullptr;
        if (!ModDetail::TryLoadModLocked(Path, Mod) || !Mod) return false;
        InitFn = Mod->Init;
        Id = Mod->Id;
    }
    if (!InitFn || !InitFn(&ModDetail::HostInstance)) return false;
    std::lock_guard Lock(ModDetail::ModMutex());
    for (auto& M : ModDetail::LoadedMods()) {
        if (M.Id == Id) M.Initialized = true;
    }
    return true;
}

const SplatModHost* HostApi() {
    return &ModDetail::HostInstance;
}

} // namespace SplatPortEngine::Runtime::Mods
