#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <chrono>
#include <ctime>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static uint64_t ComputeInitialBaseTime() {
    // Cafe OSTime epoch is 2000-01-01T00:00:00Z (946684800 seconds after Unix epoch).
    constexpr int64_t CafeEpochUnixSeconds = 946684800ll;
    const auto NowSec =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const int64_t DeltaSec = NowSec > CafeEpochUnixSeconds ? (NowSec - CafeEpochUnixSeconds) : 0;
    return static_cast<uint64_t>(DeltaSec) * TimerClock;
}

uint64_t BaseTimeTicks() {
    static const uint64_t Base = ComputeInitialBaseTime();
    return Base;
}

static uint32_t SystemInfoGuestAddr() {
    static uint32_t Cached = 0;
    if (!Cached) Cached = CoreInitAllocSystemBlock(0x28u);
    return Cached;
}

static void OSGetSystemTime(CPUState* Cpu) {
    const uint64_t Ticks = SystemTicks();
    Ret(Cpu) = static_cast<uint32_t>(Ticks >> 32);
    RetLo(Cpu) = static_cast<uint32_t>(Ticks);
}

static void OSGetTime(CPUState* Cpu) {
    const uint64_t Ticks = BaseTimeTicks() + SystemTicks();
    Ret(Cpu) = static_cast<uint32_t>(Ticks >> 32);
    RetLo(Cpu) = static_cast<uint32_t>(Ticks);
}

static void OSGetTick(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(SystemTicks());
}

static void OSGetSystemInfo(CPUState* Cpu) {
    const uint32_t Info = SystemInfoGuestAddr();
    if (Info && MemoryAccessible(Cpu->mem, Info, 0x28u)) {
        Write32(Cpu->mem, Info + 0x00u, BusClock);
        Write32(Cpu->mem, Info + 0x04u, CoreClock);
        Write64(Cpu->mem, Info + 0x08u, BaseTimeTicks());
        Write32(Cpu->mem, Info + 0x10u, 0x00080000u);
        Write32(Cpu->mem, Info + 0x14u, 0x00200000u);
        Write32(Cpu->mem, Info + 0x18u, 0x00080000u);
        Write32(Cpu->mem, Info + 0x1Cu, CoreClock / BusClock);
    }
    Ret(Cpu) = Info;
}

static void OSTicksToCalendarTime(CPUState* Cpu) {
    const int64_t Ticks = static_cast<int64_t>((uint64_t(Arg(Cpu, 0)) << 32) | Arg(Cpu, 1));
    const uint32_t Out = Arg(Cpu, 2);
    if (!Out || !GuestRange(Cpu, Out, 0x28u)) return;

    // Cafe OS OSTime epoch starts at 2000-01-01T00:00:00Z (Unix timestamp 946684800).
    constexpr int64_t CafeEpochUnixSeconds = 946684800ll;
    int64_t WholeSec = Ticks / static_cast<int64_t>(TimerClock);
    int64_t RemTicks = Ticks % static_cast<int64_t>(TimerClock);
    if (RemTicks < 0) {
        RemTicks += static_cast<int64_t>(TimerClock);
        --WholeSec;
    }
    const uint64_t SubSecUs = static_cast<uint64_t>(RemTicks) * MicrosPerSecond / TimerClock;
    const std::time_t UnixTime = static_cast<std::time_t>(WholeSec + CafeEpochUnixSeconds);
    std::tm Tm{};
#if defined(_WIN32)
    gmtime_s(&Tm, &UnixTime);
#else
    gmtime_r(&UnixTime, &Tm);
#endif
    Write32(Cpu->mem, Out + 0x00u, static_cast<uint32_t>(Tm.tm_sec));
    Write32(Cpu->mem, Out + 0x04u, static_cast<uint32_t>(Tm.tm_min));
    Write32(Cpu->mem, Out + 0x08u, static_cast<uint32_t>(Tm.tm_hour));
    Write32(Cpu->mem, Out + 0x0Cu, static_cast<uint32_t>(Tm.tm_mday));
    Write32(Cpu->mem, Out + 0x10u, static_cast<uint32_t>(Tm.tm_mon));
    Write32(Cpu->mem, Out + 0x14u, static_cast<uint32_t>(Tm.tm_year + 1900));
    Write32(Cpu->mem, Out + 0x18u, static_cast<uint32_t>(Tm.tm_wday));
    Write32(Cpu->mem, Out + 0x1Cu, static_cast<uint32_t>(Tm.tm_yday));
    Write32(Cpu->mem, Out + 0x20u, static_cast<uint32_t>(SubSecUs / 1000u));
    Write32(Cpu->mem, Out + 0x24u, static_cast<uint32_t>(SubSecUs % 1000u));
}

static void OSGetCoreId(CPUState* Cpu) {
    Ret(Cpu) = CurrentCore();
}
static void OSGetMainCoreId(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void OSDisableInterrupts(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void OSRestoreInterrupts(CPUState* Cpu) {
    Ret(Cpu) = Arg(Cpu, 0);
}

void RegisterMiscTime(CPUState* Cpu) {
#ifdef ADDR_OSGetSystemTime
    OsRegister(Cpu, ADDR_OSGetSystemTime, OSGetSystemTime);
#endif
#ifdef ADDR_OSGetTime
    OsRegister(Cpu, ADDR_OSGetTime, OSGetTime);
#endif
#ifdef ADDR_OSGetSystemInfo
    OsRegister(Cpu, ADDR_OSGetSystemInfo, OSGetSystemInfo);
#endif
#ifdef ADDR_OSGetTick
    OsRegister(Cpu, ADDR_OSGetTick, OSGetTick);
#endif
#ifdef ADDR_OSTicksToCalendarTime
    OsRegister(Cpu, ADDR_OSTicksToCalendarTime, OSTicksToCalendarTime);
#endif
#ifdef ADDR_OSGetCoreId
    OsRegister(Cpu, ADDR_OSGetCoreId, OSGetCoreId);
#endif
#ifdef ADDR_OSGetMainCoreId
    OsRegister(Cpu, ADDR_OSGetMainCoreId, OSGetMainCoreId);
#endif
#ifdef ADDR_OSDisableInterrupts
    OsRegister(Cpu, ADDR_OSDisableInterrupts, OSDisableInterrupts);
#endif
#ifdef ADDR_OSRestoreInterrupts
    OsRegister(Cpu, ADDR_OSRestoreInterrupts, OSRestoreInterrupts);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
