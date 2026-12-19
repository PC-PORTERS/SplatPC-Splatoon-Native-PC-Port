#include "Cafe/CoreInit.hpp"
#include "Cafe/ErrEula.hpp"
#include "Cafe/Gx2.hpp"
#include "Cafe/NnAct.hpp"
#include "Cafe/NnNfp.hpp"
#include "Cafe/Nsysnet.hpp"
#include "Cafe/PadScore.hpp"
#include "Cafe/SndCore.hpp"
#include "Cafe/Stubs.hpp"
#include "Cafe/SysApp.hpp"
#include "Cafe/Vpad.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/HostBridgeWiring.hpp"
#include "Core/MemoryArena.hpp"
#include "Core/Paths.hpp"
#include "Core/RuntimeApi.hpp"
#include "Core/Settings.hpp"
#include "GameRevision.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/RenderApi.hpp"
#include "Hooks/Hooks.hpp"
#include "Loader/ConsoleProfile.hpp"
#include "Mods/ModLoader.hpp"
#include "Online/OnlineManager.hpp"
#include "Online/OnlineSettings.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Utils.hpp"

#include <array>
#include <atomic>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <sys/prctl.h>
#endif

extern "C" {
void Gambit_game_register(CPUState* Cpu);
void Gambit_data_init(uint8_t* Arena);
}

namespace SplatPortEngine::Runtime {

void PltAutoRegister(CPUState* Cpu);

namespace Detail {

static constexpr size_t BlankLoggerSlots = 640u;
static std::array<uint32_t, BlankLoggerSlots> BlankImportAddr{};
static std::array<std::atomic<bool>, BlankLoggerSlots> BlankImportSeen{};

template <size_t I> static void BlankImportTrampoline(CPUState* Cpu) {
    if (BlankImportSeen[I].load(std::memory_order_relaxed) || BlankImportSeen[I].exchange(true)) return;
    Utils::TraceLog(Utils::LogLevel::Info, "IMPORT", "First blank import %08X lr=%08X r3=%08X", BlankImportAddr[I],
                    Cpu->lr, Cpu->r[3]);
}

template <size_t... I> static constexpr std::array<HostFunc, sizeof...(I)> MakeBlankLoggers(std::index_sequence<I...>) {
    return {&BlankImportTrampoline<I>...};
}

static HostFunc AcquireBlankLogger(unsigned Slot, uint32_t Addr) {
    static constexpr auto Loggers = MakeBlankLoggers(std::make_index_sequence<BlankLoggerSlots>{});
    if (Slot >= BlankLoggerSlots) return nullptr;
    BlankImportAddr[Slot] = Addr;
    return Loggers[Slot];
}

static std::filesystem::path ResolveMetadataPath() {
    if (const std::string Env = Utils::GetEnv("SPLATPORT_TITLE_METADATA"); !Env.empty()) return Env;
    return ResolveContentRoot().parent_path() / "meta" / "meta.xml";
}

static bool ConfigureProfile(CPUState* Cpu) {
    try {
        std::optional<uint32_t> Selected;
        if (const std::string RegEnv = Utils::GetEnv("SPLATPORT_CONSOLE_REGION"); !RegEnv.empty())
            Selected = Loader::ParseConsoleRegion(RegEnv);

        const auto Regions = Loader::ReadNativeRegions(ResolveMetadataPath(), Selected);
        Cafe::McpSystemProfile Profile{};
        Profile.ProductArea = Regions.ConsoleRegion;
        Profile.GameRegion = Regions.TitleRegions;
        Cafe::McpConfigureProfile(Cpu, Profile);
        Cafe::SysAppConfigureTitle(Cpu, Regions.ConsoleRegion);

        Cafe::UcSystemProfile Uc{1u, 0u};
        std::string Fallback = Online::OnlineManager::ActiveBackend().PreferredConsoleLanguage();
        if (Fallback.empty() && Online::OnlineManager::IsOnline()) Fallback = "1";
        const std::string Lang = Online::ResolveSetting("SPLATPORT_CONSOLE_LANGUAGE", "language", Fallback);
        if (!Lang.empty()) Uc.Language = Loader::ParseNativeUcScalar(Lang, 11u);
        if (const std::string Country = Utils::GetEnv("SPLATPORT_COUNTRY_REGISTRATION"); !Country.empty()) {
            Uc.CountryRegistration = Loader::ParseNativeUcScalar(Country, 255u);
        }
        Cafe::UcConfigureProfile(Cpu, Uc);
        Utils::TraceLog(Utils::LogLevel::Info, "BOOT", "Profile console=0x%X regions=0x%X lang=%u",
                        Regions.ConsoleRegion, Regions.TitleRegions, Uc.Language);
        return true;
    } catch (const std::exception& Ex) {
        Utils::TraceLog(Utils::LogLevel::Error, "BOOT", "Console profile setup failed: %s", Ex.what());
        return false;
    }
}

static void SeedGuestHeapAllocator(uint8_t* Arena) {
    constexpr uint32_t Base = Manifest::Globals::Allocator;
    constexpr uint32_t Sentinel = Base + 0x20u;
    constexpr uint32_t ExtentHdr = Base + 0x28u;
    constexpr uint32_t FreeNode = 0x20000008u;
    constexpr uint32_t FreeSize = 0x07FFF000u;
    constexpr uint32_t HeapStart = 0x20000000u;
    constexpr uint32_t HeapEnd = FreeNode + FreeSize;

    Write32(Arena, Base + 0x00u, 0x02080101u);
    Write32(Arena, Base + 0x08u, 0x00020000u);
    Write32(Arena, Base + 0x10u, FreeNode);
    Write32(Arena, Base + 0x1Cu, 0u);
    Write32(Arena, Sentinel + 0u, FreeNode);
    Write32(Arena, Sentinel + 4u, FreeNode);
    Write32(Arena, FreeNode - 4u, FreeSize);
    Write32(Arena, FreeNode + 0u, Sentinel);
    Write32(Arena, FreeNode + 4u, Sentinel);
    Write32(Arena, ExtentHdr + 0u, HeapStart);
    Write32(Arena, ExtentHdr + 4u, HeapEnd);
    Write32(Arena, Base + 0x30u, HeapStart);
    Write32(Arena, Base + 0x34u, HeapEnd);
    Write32(Arena, Base + 0x3Cu, ExtentHdr);
}

static void RegisterOsModules(CPUState* Cpu, uint8_t* Arena, OverlayHostMapping* OverlayMap) {
    PltAutoRegister(Cpu);
    const HostFunc BlankStub = Cpu->dispatch_table[Manifest::Globals::BlankStub >> 2];

    Cafe::CoreInitMemoryInit(Arena, true);
    Cafe::RegisterCoreInit(Cpu);
    Cafe::OverlaySetMapper(Cpu, MapOverlayArena, OverlayMap);
    Cafe::RegisterGx2(Cpu);
    Cafe::RegisterSndCore(Cpu);
    Cafe::InitGameControllers();
    Cafe::RegisterVpad(Cpu);
    Cafe::RegisterPadScore(Cpu);
    Cafe::RegisterStubs(Cpu);
    Cafe::RegisterNsysnet(Cpu);
    Cafe::RegisterNnAct(Cpu);
    Cafe::RegisterNnNfp(Cpu);
    Cafe::RegisterSysApp(Cpu);

    Gambit_game_register(Cpu);
    Hooks::InstallBranchTables(Cpu);
    Hooks::InstallBroadcastGuard();
    Hooks::InstallCameraStabilityHooks();
    Cafe::InstallNetProbes(Cpu);
    Mods::InitMods(Cpu);
    Cafe::RegisterErrEula(Cpu);

    unsigned BlankCount = 0;
    for (uint32_t Addr = Manifest::Globals::PltBegin; Addr < Manifest::Globals::PltEnd; Addr += 4u) {
        if (Cpu->dispatch_table[Addr >> 2] == BlankStub) {
            if (HostFunc Logger = AcquireBlankLogger(BlankCount, Addr)) Cpu->dispatch_table[Addr >> 2] = Logger;
            ++BlankCount;
        }
    }
    Utils::TraceLog(Utils::LogLevel::Info, "IMPORT", "%u PLT slots bound to blank logger", BlankCount);
}

} // namespace Detail

} // namespace SplatPortEngine::Runtime

int main(int Argc, char** Argv) {
    using namespace SplatPortEngine;
    using namespace SplatPortEngine::Runtime;

#if defined(__linux__)
    prctl(PR_SET_TIMERSLACK, 1UL);
#endif
    Settings::Load();
    if (const int EarlyExit = Mods::LoadAndEarlyInit(Argc, Argv, SPLATPORT_GAME_REVISION); EarlyExit >= 0) {
        return EarlyExit;
    }
    Online::OnlineManager::Boot();
    Renderer::Ui::SetGameDisplayTitle("Splatoon");

    const size_t ArenaSize = size_t(Common::MemoryLayout::ArenaEnd);
    auto ArenaDeleter = [ArenaSize](uint8_t* Ptr) {
        if (Ptr) FreeGuestArena(Ptr, ArenaSize);
    };
    std::unique_ptr<uint8_t, decltype(ArenaDeleter)> Arena(AllocateGuestArena(ArenaSize), ArenaDeleter);
    if (!Arena) {
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "BOOT",
                                         "Failed to allocate guest arena");
        return 1;
    }
    auto DispatchDeleter = [](HostFunc* Ptr) {
        if (Ptr) FreeDispatchTable(Ptr, DispatchEntries);
    };
    std::unique_ptr<HostFunc[], decltype(DispatchDeleter)> DispatchTable(AllocateDispatchTable(DispatchEntries),
                                                                         DispatchDeleter);
    if (!DispatchTable) {
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "BOOT",
                                         "Failed to allocate dispatch table");
        return 1;
    }

    CPUState CpuReg{};
    CpuReg.mem = Arena.get();
    CpuReg.dispatch_table = DispatchTable.get();
    CpuReg.dispatch_size = DispatchEntries;
    CpuReg.guest_memory_size = ArenaSize;
    auto OverlayMap = std::make_unique<OverlayHostMapping>(Arena.get());
    if (!Detail::ConfigureProfile(&CpuReg)) return 1;

    Detail::RegisterOsModules(&CpuReg, Arena.get(), OverlayMap.get());
    InstallRendererHostBridge();
    RegisterDefaultMenuTabs();
    InstallWriteWatchIntegration(&CpuReg);

    Gambit_data_init(Arena.get());
    Cafe::CoreInitDimportRepatch(&CpuReg);
    Detail::SeedGuestHeapAllocator(Arena.get());

    CPUState Cpu{};
    Cpu.mem = Arena.get();
    Cpu.dispatch_table = DispatchTable.get();
    Cpu.dispatch_size = DispatchEntries;
    Cpu.guest_memory_size = ArenaSize;
    Cpu.gqr[2] = (4u << 16) | 4u;
    Cpu.gqr[3] = (5u << 16) | 5u;
    Cpu.gqr[4] = (6u << 16) | 6u;
    Cpu.gqr[5] = (7u << 16) | 7u;
    Cpu.r[1] = 0x1FC00000u - 8u;
    Cpu.r[2] = Manifest::Identity::Sda2Base;
    Cpu.r[13] = Manifest::Identity::SdaBase;

    RunConstructors(&Cpu, Manifest::Globals::Ctors, Manifest::Globals::CtorsDone);
    Write32(Arena.get(), Manifest::Globals::TlsHandle, 0u);

    SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "BOOT",
                                     "Entering RPX entry point 0x%08X (rev %d)", Manifest::Identity::EntryPoint,
                                     SPLATPORT_GAME_REVISION);
    const int32_t Result = RunEntry(&Cpu, Manifest::Identity::EntryPoint, 0u, 0u);

    Renderer::Gx2::StopRenderThread();
    Renderer::Gx2::FinishGpuWork();
    Mods::ShutdownMods();
    Renderer::Gx2::ShutdownRenderer();
    Cafe::SndCoreShutdown();
    Cafe::CoreInitAlarmShutdown();
    Online::OnlineManager::Shutdown();
    return Result;
}
