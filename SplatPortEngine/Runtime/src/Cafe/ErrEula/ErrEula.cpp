#include "Cafe/CoreInit.hpp"
#include "Cafe/ErrEula.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"

#include <array>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {

struct ErrEulaStateOwner {
    std::mutex Mutex;
    std::unordered_map<const uint8_t*, ErrEulaSnapshot> States;
};

static ErrEulaStateOwner& GetErrEulaOwner() {
    static auto* Owner = new ErrEulaStateOwner;
    return *Owner;
}

[[noreturn]] static void ErrEulaUnsupported(const char* ApiName) {
    Utils::TraceLog(Utils::LogLevel::Error, "erreula", "unsupported active capability: %s", ApiName);
    throw std::runtime_error(std::string("ErrEula active UI capability unavailable: ") + ApiName);
}

static bool IsValidGuestPointer(const CPUState* Cpu, uint32_t Value) {
    return Cpu && Cpu->mem && Value && Value < Cpu->guest_memory_size &&
           Cpu->guest_memory_size <= Common::MemoryLayout::ArenaEnd && MemoryAccessible(Cpu->mem, Value, 1u);
}

static void ErrEulaSetVersion(CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.States[Cpu->mem].Version = Arg(Cpu, 0);
}

static void ErrEulaCreate(CPUState* Cpu) {
    if (!IsValidGuestPointer(Cpu, Arg(Cpu, 0)) || !IsValidGuestPointer(Cpu, Arg(Cpu, 3))) {
        throw std::runtime_error("ErrEulaCreate requires valid work memory and FSClient");
    }

    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& State = Owner.States[Cpu->mem];
    if (State.Initialized) throw std::runtime_error("ErrEulaCreate called with a live instance");

    const uint32_t Version = State.Version;
    State = {};
    State.Version = Version;
    State.WorkMemory = Arg(Cpu, 0);
    State.Region = Arg(Cpu, 1);
    State.Language = Arg(Cpu, 2);
    State.FsClient = Arg(Cpu, 3);
    State.Initialized = true;

    Utils::TraceLog(Utils::LogLevel::Info, "erreula",
                    "initialized version=%u work=%08X region=%u language=%u FSClient=%08X state=Hidden", State.Version,
                    State.WorkMemory, State.Region, State.Language, State.FsClient);
}

static void ErrEulaDestroy(CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& State = Owner.States[Cpu->mem];
    const uint32_t Version = State.Version;
    State = {};
    State.Version = Version;
}

static void ErrEulaGetStateErrorViewer(CPUState* Cpu) {
    Ret(Cpu) = ErrEulaGetSnapshot(Cpu).ViewerState;
}
static void ErrEulaIsAppearHomeNixSign(CPUState* Cpu) {
    Ret(Cpu) = ErrEulaGetSnapshot(Cpu).HomeNix ? 1u : 0u;
}
static void ErrEulaGetResultCode(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(ErrEulaGetSnapshot(Cpu).ResultCode);
}

static void ErrEulaGetResultType(CPUState* Cpu) {
    const ErrEulaSnapshot State = ErrEulaGetSnapshot(Cpu);
    if (State.ResultCode != -1) ErrEulaUnsupported("GetResultType mapping");
    Ret(Cpu) = 0u;
}

static void ErrEulaGetSelectButtonNumError(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(ErrEulaGetSnapshot(Cpu).SelectedButton);
}

static void ErrEulaIsDecideSelectButtonError(CPUState* Cpu) {
    Ret(Cpu) = ErrEulaGetSnapshot(Cpu).SelectedButton != -1 ? 1u : 0u;
}

static void ErrEulaIsDecideSelectLeftButtonError(CPUState* Cpu) {
    Ret(Cpu) = ErrEulaGetSnapshot(Cpu).SelectedButton == 0 ? 1u : 0u;
}

static void ErrEulaIsDecideSelectRightButtonError(CPUState* Cpu) {
    Ret(Cpu) = ErrEulaGetSnapshot(Cpu).SelectedButton == 1 ? 1u : 0u;
}

static void ErrEulaIsSelectCursorActive(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void ErrEulaChangeLang(CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.States[Cpu->mem].Language = Arg(Cpu, 0);
}

static void ErrEulaSetControllerRemo(CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.States[Cpu->mem].Controller = Arg(Cpu, 0);
}

static void ErrEulaPlayAppearSE(CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.States[Cpu->mem].PlayAppearSound = Arg(Cpu, 0) != 0u;
}

static void ErrEulaDisappearHomeNixSign(CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.States[Cpu->mem].HomeNix = false;
}

static void ErrEulaDisappearError(CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& State = Owner.States[Cpu->mem];
    State.ViewerState = 0u;
    State.SelectedButton = -1;
}

static void ErrEulaInactiveCalc(CPUState* Cpu) {
    if (ErrEulaGetSnapshot(Cpu).HomeNix) ErrEulaUnsupported("Calc/input/fade");
}

static void ErrEulaInactiveDraw(CPUState* Cpu) {
    if (ErrEulaGetSnapshot(Cpu).HomeNix) ErrEulaUnsupported("Draw/render");
}

static void ErrEulaAppearError(CPUState* Cpu) {
    if (IsValidGuestPointer(Cpu, Arg(Cpu, 0)) && MemoryAccessible(Cpu->mem, Arg(Cpu, 0), 0x14u)) {
        const uint32_t CallerLr =
            IsValidGuestPointer(Cpu, Cpu->r[1] + 0x14u) ? Read32(Cpu->mem, Cpu->r[1] + 0x14u) : 0u;
        Utils::TraceLog(Utils::LogLevel::Info, "erreula", "AppearError type=%u code=%d lr=%08X caller_lr=%08X",
                        Read32(Cpu->mem, Arg(Cpu, 0)), static_cast<int32_t>(Read32(Cpu->mem, Arg(Cpu, 0) + 0x10u)),
                        Cpu->lr, CallerLr);
    }

    // Confirm the first button immediately so the game follows its normal OK path without an error overlay.
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    auto& State = Owner.States[Cpu->mem];
    State.ViewerState = 2u;
    State.SelectedButton = 0;
}

static void ErrEulaAppearHomeNixSign(CPUState*) {
    ErrEulaUnsupported("AppearHomeNixSign");
}
static void ErrEulaJump(CPUState*) {
    ErrEulaUnsupported("Jump");
}

struct ErrEulaExport {
    const char* Name;
    HostFunc Handler;
};

static constexpr ErrEulaExport ErrEulaExports[] = {
    {"ErrEulaSetVersion__3RplFi", ErrEulaSetVersion},
    {"ErrEulaCreate__3RplFPUcQ3_2nn7erreula10RegionTypeQ3_2nn7erreula8LangTypeP8FSClient", ErrEulaCreate},
    {"ErrEulaDestroy__3RplFv", ErrEulaDestroy},
    {"ErrEulaGetStateErrorViewer__3RplFv", ErrEulaGetStateErrorViewer},
    {"ErrEulaIsAppearHomeNixSign__3RplFv", ErrEulaIsAppearHomeNixSign},
    {"ErrEulaGetResultCode__3RplFv", ErrEulaGetResultCode},
    {"ErrEulaGetResultType__3RplFv", ErrEulaGetResultType},
    {"ErrEulaGetSelectButtonNumError__3RplFv", ErrEulaGetSelectButtonNumError},
    {"ErrEulaIsDecideSelectButtonError__3RplFv", ErrEulaIsDecideSelectButtonError},
    {"ErrEulaIsDecideSelectLeftButtonError__3RplFv", ErrEulaIsDecideSelectLeftButtonError},
    {"ErrEulaIsDecideSelectRightButtonError__3RplFv", ErrEulaIsDecideSelectRightButtonError},
    {"ErrEulaIsSelectCursorActive__3RplFv", ErrEulaIsSelectCursorActive},
    {"ErrEulaChangeLang__3RplFQ3_2nn7erreula8LangType", ErrEulaChangeLang},
    {"ErrEulaSetControllerRemo__3RplFQ3_2nn7erreula14ControllerType", ErrEulaSetControllerRemo},
    {"ErrEulaPlayAppearSE__3RplFb", ErrEulaPlayAppearSE},
    {"ErrEulaDisappearHomeNixSign__3RplFv", ErrEulaDisappearHomeNixSign},
    {"ErrEulaDisappearError__3RplFv", ErrEulaDisappearError},
    {"ErrEulaCalc__3RplFRCQ3_2nn7erreula14ControllerInfo", ErrEulaInactiveCalc},
    {"ErrEulaDrawTV__3RplFv", ErrEulaInactiveDraw},
    {"ErrEulaDrawDRC__3RplFv", ErrEulaInactiveDraw},
    {"ErrEulaAppearError__3RplFRCQ3_2nn7erreula9AppearArg", ErrEulaAppearError},
    {"ErrEulaAppearHomeNixSign__3RplFRCQ3_2nn7erreula14HomeNixSignArg", ErrEulaAppearHomeNixSign},
    {"ErrEulaJump__3RplFPCcUi", ErrEulaJump},
};

void RegisterErrEula(CPUState* Cpu, uint32_t ThunkBegin) {
    if (!Cpu || !Cpu->dispatch_table || (ThunkBegin & 3u) || !ThunkBegin ||
        uint64_t(ThunkBegin) / 4u + std::size(ErrEulaExports) > Cpu->dispatch_size) {
        throw std::runtime_error("ErrEula native export namespace does not fit dispatch table");
    }

    for (size_t I = 0; I < std::size(ErrEulaExports); ++I) {
        const HostFunc Previous = Cpu->dispatch_table[(ThunkBegin >> 2) + I];
        if (Previous && Previous != ErrEulaExports[I].Handler) {
            throw std::runtime_error("ErrEula native export namespace collision");
        }
    }

    std::array<DynLoadExport, std::size(ErrEulaExports)> Declarations{};
    for (size_t I = 0; I < std::size(ErrEulaExports); ++I) {
        const uint32_t Address = ThunkBegin + static_cast<uint32_t>(I) * 4u;
        OsRegister(Cpu, Address, ErrEulaExports[I].Handler);
        Declarations[I] = {ErrEulaExports[I].Name, DynLoadExport::Kind::Code, Address};
    }
    DynLoadRegisterModule(Cpu, "erreula.rpl", Declarations);
}

ErrEulaSnapshot ErrEulaGetSnapshot(const CPUState* Cpu) {
    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    const auto Found = Owner.States.find(Cpu->mem);
    return Found == Owner.States.end() ? ErrEulaSnapshot{} : Found->second;
}

void ErrEulaForgetArena(const CPUState* Cpu) {
    if (!Cpu || !Cpu->mem) return;

    auto& Owner = GetErrEulaOwner();
    std::lock_guard Lock(Owner.Mutex);
    Owner.States.erase(Cpu->mem);
}

} // namespace SplatPortEngine::Runtime::Cafe
