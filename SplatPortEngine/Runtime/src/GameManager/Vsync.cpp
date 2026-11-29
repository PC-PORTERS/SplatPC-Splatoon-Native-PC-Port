#include "GameManager/Vsync.hpp"

#include "Core/HostTiming.hpp"
#include "Core/OsCommon.hpp"
#include "Core/Settings.hpp"
#include "Gx2/Perf.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Runtime::GameManager {

namespace Detail {

std::atomic<uint32_t> SwapCounter{0};
std::atomic<uint32_t> FlipCounter{0};
std::atomic<uint64_t> LastFlipTicks{0};
std::atomic<uint64_t> LastVsyncTicks{0};
std::atomic<uint32_t> SwapInterval{1};
std::atomic<float> LastVsyncWaitMs{0.0f};
std::atomic<float> LastPresentWaitMs{0.0f};

// Wii U NTSC TV refresh rate is 60000 / 1001 (~59.94 Hz).
inline constexpr uint64_t FrameNumerator = 60'000ull;
inline constexpr uint64_t FrameDenominator = 1'001ull;

uint64_t VblankWaiter::TickForIndex(uint64_t Index) {
    const uint64_t Cycle = uint64_t(Cafe::TimerClock) * 1001ull;
    return (Index / 60000ull) * Cycle + (Index % 60000ull) * Cycle / 60000ull;
}

uint64_t VblankWaiter::CurrentTick(uint64_t Now) {
    const uint64_t Cycle = uint64_t(Cafe::TimerClock) * 1001ull;
    uint64_t Index = (Now / Cycle) * 60000ull + (Now % Cycle) * 60000ull / Cycle;
    if (TickForIndex(Index + 1ull) <= Now) ++Index;
    return TickForIndex(Index);
}

uint64_t VblankWaiter::NextTick(uint64_t Now) {
    const uint64_t Cycle = uint64_t(Cafe::TimerClock) * 1001ull;
    const uint64_t Index = (Now / Cycle) * 60000ull + (Now % Cycle) * 60000ull / Cycle + 1ull;
    uint64_t Target = TickForIndex(Index);
    if (Target <= Now) Target = TickForIndex(Index + 1ull);
    return Target;
}

uint64_t VblankWaiter::Target(uint64_t Now) const {
    const uint64_t Current = CurrentTick(Now);
    return (Initialized && Current > Observed) ? Current : NextTick(Now);
}

void VblankWaiter::Complete(uint64_t Now) {
    Observed = CurrentTick(Now);
    Initialized = true;
}

void SleepToTick(uint64_t TargetTicks) {
    HostSleepUntil(Cafe::BootTime + std::chrono::nanoseconds(Cafe::TicksToNanos(TargetTicks) + 1ull));
}

} // namespace Detail

std::atomic<uint32_t>& SwapCountAtomic() {
    return Detail::SwapCounter;
}

std::atomic<uint32_t>& FlipCountAtomic() {
    return Detail::FlipCounter;
}

std::atomic<uint64_t>& LastFlipTicksAtomic() {
    return Detail::LastFlipTicks;
}

std::atomic<uint64_t>& LastVsyncTicksAtomic() {
    return Detail::LastVsyncTicks;
}

std::atomic<uint32_t>& SwapIntervalAtomic() {
    return Detail::SwapInterval;
}

std::atomic<float>& LastVsyncWaitMsAtomic() {
    return Detail::LastVsyncWaitMs;
}

std::atomic<float>& LastPresentWaitMsAtomic() {
    return Detail::LastPresentWaitMs;
}

void PaceFlip() {
    static const int PacingMode = [] {
        const char* Value = std::getenv("SPLATPORT_FRAME_PACING");
        if (!Value || !*Value) Value = std::getenv("RBREW_FRAME_PACING");
        if (Value && Value[0] == '0') return 0;
        if (Value && std::strcmp(Value, "vsync") == 0) return 1;
        return 2;
    }();

    uint32_t Effective = Detail::SwapInterval.load(std::memory_order_relaxed);
    if (!PacingMode || !Effective) return;
    if (Settings::GFps30.load(std::memory_order_relaxed)) Effective = std::max(Effective, 2u);

    const uint64_t Cycle = uint64_t(Cafe::TimerClock) * Detail::FrameDenominator;
    auto VblankIndex = [Cycle](uint64_t Ticks) {
        return (Ticks / Cycle) * Detail::FrameNumerator + (Ticks % Cycle) * Detail::FrameNumerator / Cycle;
    };

    static uint64_t LastFlipIndex = 0;
    const uint64_t Now = Cafe::SystemTicks();
    const uint64_t NowIndex = VblankIndex(Now);
    const uint64_t TargetIndex =
        PacingMode == 1 ? std::max<uint64_t>(LastFlipIndex + Effective, NowIndex + 1ull) : (LastFlipIndex + Effective);

    if (LastFlipIndex && TargetIndex > NowIndex) {
        Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Vsync);
        const auto WaitStart = std::chrono::steady_clock::now();
        Detail::SleepToTick(Detail::VblankWaiter::TickForIndex(TargetIndex));
        Detail::LastVsyncWaitMs.fetch_add(
            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - WaitStart).count(),
            std::memory_order_relaxed);
        LastFlipIndex = TargetIndex;
    } else {
        LastFlipIndex = NowIndex;
    }
}

} // namespace SplatPortEngine::Runtime::GameManager
