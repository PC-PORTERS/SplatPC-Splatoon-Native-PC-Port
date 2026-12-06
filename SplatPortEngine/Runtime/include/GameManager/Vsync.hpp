#pragma once

#include <atomic>
#include <cstdint>

// Host frame pacing and swap/present counters shared by GX2 HLE.
namespace SplatPortEngine::Runtime::GameManager {

namespace Detail {

struct VblankWaiter {
    uint64_t Observed{0};
    bool Initialized{false};

    static uint64_t TickForIndex(uint64_t Index);
    static uint64_t CurrentTick(uint64_t Now);
    static uint64_t NextTick(uint64_t Now);
    uint64_t Target(uint64_t Now) const;
    void Complete(uint64_t Now);
};

void SleepToTick(uint64_t TargetTicks);

} // namespace Detail

std::atomic<uint32_t>& SwapCountAtomic();
std::atomic<uint32_t>& FlipCountAtomic();
std::atomic<uint64_t>& LastFlipTicksAtomic();
std::atomic<uint64_t>& LastVsyncTicksAtomic();
std::atomic<uint32_t>& SwapIntervalAtomic();
std::atomic<float>& LastVsyncWaitMsAtomic();
std::atomic<float>& LastPresentWaitMsAtomic();

void PaceFlip();

} // namespace SplatPortEngine::Runtime::GameManager
