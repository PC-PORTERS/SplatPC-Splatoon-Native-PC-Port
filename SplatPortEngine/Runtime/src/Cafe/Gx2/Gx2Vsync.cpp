#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/HostTiming.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Settings.hpp"
#include "Gx2/Perf.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

struct VblankWaiter {
    uint64_t Observed{0};
    bool Initialized{false};

    static uint64_t TickForIndex(uint64_t Index) {
        const uint64_t Cycle = uint64_t(TimerClock) * 1001ull;
        return (Index / 60000ull) * Cycle + (Index % 60000ull) * Cycle / 60000ull;
    }

    static uint64_t CurrentTick(uint64_t Now) {
        const uint64_t Cycle = uint64_t(TimerClock) * 1001ull;
        uint64_t Index = (Now / Cycle) * 60000ull + (Now % Cycle) * 60000ull / Cycle;
        if (TickForIndex(Index + 1ull) <= Now) ++Index;
        return TickForIndex(Index);
    }

    static uint64_t NextTick(uint64_t Now) {
        const uint64_t Cycle = uint64_t(TimerClock) * 1001ull;
        const uint64_t Index = (Now / Cycle) * 60000ull + (Now % Cycle) * 60000ull / Cycle + 1ull;
        uint64_t Target = TickForIndex(Index);
        if (Target <= Now) Target = TickForIndex(Index + 1ull);
        return Target;
    }

    uint64_t Target(uint64_t Now) const {
        const uint64_t Cur = CurrentTick(Now);
        return (Initialized && Cur > Observed) ? Cur : NextTick(Now);
    }

    void Complete(uint64_t Now) {
        Observed = CurrentTick(Now);
        Initialized = true;
    }
};

// Return address of Splatoon v288's Inkopolis Plaza frame-pacer callsite around GX2WaitForVsync.
inline constexpr uint32_t AddrPlazaWaitLoopCaller = 0x02796D7Cu;
inline constexpr uint32_t PacerFlagStructOffset = 0x74u;

// Wii U NTSC TV refresh rate is 60000 / 1001 (~59.94 Hz).
inline constexpr uint64_t NtscFrameNumerator = 60'000ull;
inline constexpr uint64_t NtscFrameDenominator = 1'001ull;

static void SleepToTick(uint64_t TargetTicks) {
    HostSleepUntil(BootTime + std::chrono::nanoseconds(TicksToNanos(TargetTicks) + 1ull));
}

void PaceFlip() {
    static const int PacingMode = [] {
        const char* V = std::getenv("SPLATPORT_FRAME_PACING");
        if (!V || !*V) V = std::getenv("RBREW_FRAME_PACING");
        if (V && V[0] == '0') return 0;
        if (V && std::strcmp(V, "vsync") == 0) return 1;
        return 2;
    }();
    uint32_t Effective = SwapIntervalAtomic().load(std::memory_order_relaxed);
    if (!PacingMode || !Effective) return;
    if (Settings::GFps30.load(std::memory_order_relaxed)) Effective = std::max(Effective, 2u);

    const uint64_t Cycle = uint64_t(TimerClock) * NtscFrameDenominator;
    auto VblankIdx = [Cycle](uint64_t T) {
        return (T / Cycle) * NtscFrameNumerator + (T % Cycle) * NtscFrameNumerator / Cycle;
    };
    static uint64_t LastFlipIdx = 0;
    const uint64_t Now = SystemTicks();
    const uint64_t NowIdx = VblankIdx(Now);
    const uint64_t TargetIdx =
        PacingMode == 1 ? std::max<uint64_t>(LastFlipIdx + Effective, NowIdx + 1ull) : (LastFlipIdx + Effective);
    if (LastFlipIdx && TargetIdx > NowIdx) {
        Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Vsync);
        const auto WaitStart = std::chrono::steady_clock::now();
        SleepToTick(VblankWaiter::TickForIndex(TargetIdx));
        LastVsyncWaitMsAtomic().fetch_add(
            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - WaitStart).count(),
            std::memory_order_relaxed);
        LastFlipIdx = TargetIdx;
    } else {
        LastFlipIdx = NowIdx;
    }
}

static void GX2SetSwapInterval(CPUState* Cpu) {
    SwapIntervalAtomic().store(Arg(Cpu, 0), std::memory_order_relaxed);
}

static void GX2WaitForVsync(CPUState* Cpu) {
    const auto Start = std::chrono::steady_clock::now();
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Vsync);
    PumpWindowMessages();

    const uint64_t Now = SystemTicks();
    thread_local VblankWaiter Waiter;
    const uint64_t Target = Waiter.Target(Now);
    const bool Pacer = Cpu && Cpu->lr == AddrPlazaWaitLoopCaller;
    if (Pacer && Cpu->r[31] && MemoryAccessible(Cpu->mem, Cpu->r[31] + PacerFlagStructOffset, 4u)) {
        PacerFlagAddressAtomic().store(Cpu->r[31] + PacerFlagStructOffset, std::memory_order_relaxed);
    }
    const bool PlazaCatchUp = Pacer && ControlDefaults::ActiveSceneType(Cpu->mem) == 2 &&
                              Settings::GPlaza60Fps.load(std::memory_order_relaxed);
    if (PlazaCatchUp && FlipCountAtomic().load() == SwapCountAtomic().load()) return;

    if (Target > Now) SleepToTick(Target);
    Waiter.Complete(SystemTicks());
    auto& LastVsyncTicks = LastVsyncTicksAtomic();
    uint64_t Prev = LastVsyncTicks.load(std::memory_order_relaxed);
    while (Prev < Waiter.Observed &&
           !LastVsyncTicks.compare_exchange_weak(Prev, Waiter.Observed, std::memory_order_relaxed)) {}
    LastVsyncWaitMsAtomic().fetch_add(
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - Start).count(),
        std::memory_order_relaxed);
}

static void GX2GetSwapStatus(CPUState* Cpu) {
    if (Arg(Cpu, 0)) Write32(Cpu->mem, Arg(Cpu, 0), SwapCountAtomic().load());
    if (Arg(Cpu, 1)) Write32(Cpu->mem, Arg(Cpu, 1), FlipCountAtomic().load());
    if (Arg(Cpu, 2)) Write64(Cpu->mem, Arg(Cpu, 2), LastFlipTicksAtomic().load());
    if (Arg(Cpu, 3)) Write64(Cpu->mem, Arg(Cpu, 3), LastVsyncTicksAtomic().load());
}

void RegisterVsync(CPUState* Cpu) {
#ifdef ADDR_GX2WaitForVsync
    OsRegister(Cpu, ADDR_GX2WaitForVsync, GX2WaitForVsync);
#endif
#ifdef ADDR_GX2GetSwapStatus
    OsRegister(Cpu, ADDR_GX2GetSwapStatus, GX2GetSwapStatus);
#endif
#ifdef ADDR_GX2SetSwapInterval
    OsRegister(Cpu, ADDR_GX2SetSwapInterval, GX2SetSwapInterval);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
