#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameManager/Events.hpp"
#include "GameManager/Vsync.hpp"
#include "Gx2/Perf.hpp"

#include <chrono>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static void GX2SetSwapInterval(CPUState* Cpu) {
    GameManager::SwapIntervalAtomic().store(Arg(Cpu, 0), std::memory_order_relaxed);
}

static void GX2WaitForVsync(CPUState* Cpu) {
    const auto Start = std::chrono::steady_clock::now();
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Vsync);
    GameManager::PumpWindowMessages();

    const uint64_t Now = SystemTicks();
    thread_local GameManager::Detail::VblankWaiter Waiter;
    const uint64_t Target = Waiter.Target(Now);

    GameManager::Detail::SleepToTick(Target);
    Waiter.Complete(SystemTicks());

    auto& LastVsyncTicks = GameManager::LastVsyncTicksAtomic();
    uint64_t Prev = LastVsyncTicks.load(std::memory_order_relaxed);
    while (Prev < Waiter.Observed &&
           !LastVsyncTicks.compare_exchange_weak(Prev, Waiter.Observed, std::memory_order_relaxed)) {}

    GameManager::LastVsyncWaitMsAtomic().fetch_add(
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - Start).count(),
        std::memory_order_relaxed);
}

static void GX2GetSwapStatus(CPUState* Cpu) {
    if (Arg(Cpu, 0)) Write32(Cpu->mem, Arg(Cpu, 0), GameManager::SwapCountAtomic().load());
    if (Arg(Cpu, 1)) Write32(Cpu->mem, Arg(Cpu, 1), GameManager::FlipCountAtomic().load());
    if (Arg(Cpu, 2)) Write64(Cpu->mem, Arg(Cpu, 2), GameManager::LastFlipTicksAtomic().load());
    if (Arg(Cpu, 3)) Write64(Cpu->mem, Arg(Cpu, 3), GameManager::LastVsyncTicksAtomic().load());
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
