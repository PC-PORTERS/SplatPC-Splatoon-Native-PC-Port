#if defined(_WIN32)

#include "Core/Gx2/WriteWatchDetail.hpp"
#include "Utils.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdlib>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

std::mutex WinWatchLock;
const uint8_t* WinWatchedMem{nullptr};
std::vector<uint32_t> WinPageGeneration;
std::vector<uint64_t> WinPageCollected;
std::vector<uint32_t> WinPageEpoch;
uint32_t WinCurrentGeneration{0};
std::vector<void*> WinWrittenBuffer;
uint64_t WinQueriesCount{0};
uint64_t WinChecksCount{0};
uint64_t WinReusedCount{0};
uint64_t WinRangeHitsCount{0};
std::unordered_map<uint64_t, RangeGeneration> WinRangeGenerations;
std::atomic<uint64_t> WinRangeRevision{1};
std::atomic<uint32_t> WinCurrentEpoch{1};
thread_local bool WinThreadEpochReuse{false};
thread_local const uint8_t* WinThreadObservedMem{nullptr};
thread_local FastRangeMru WinThreadFastMru[16]{};

bool WinTrackingDisabled() {
    static const bool Disabled = [] {
        return Utils::GetEnvFlag("SPLAT_WRITE_WATCH_DISABLE") || Utils::GetEnvFlag("RBREW_WRITE_WATCH_DISABLE");
    }();
    return Disabled;
}

static uint64_t WindowPages() {
    static const uint64_t Pages = [] {
        std::string Val = Utils::GetEnv("SPLAT_WRITE_WATCH_WINDOW");
        if (Val.empty()) Val = Utils::GetEnv("RBREW_WRITE_WATCH_WINDOW");
        const uint64_t N = !Val.empty() ? std::strtoull(Val.c_str(), nullptr, 10) : 16u;
        return (N != 0u && !(N & (N - 1u))) ? N : 16u;
    }();
    return Pages;
}

void WinSelectArena(const uint8_t* Mem) {
    if (Mem == WinWatchedMem) return;
    WinWatchedMem = Mem;
    WinPageGeneration.assign(size_t(1) << 20, 0u);
    WinPageCollected.assign((size_t(1) << 20) / 64u, 0u);
    WinPageEpoch.assign(size_t(1) << 20, 0u);
    WinCurrentGeneration = 0u;
    WinRangeGenerations.clear();
}

static void ObserverTrampoline(uint32_t Address, uint32_t Size, void*) noexcept {
    NotifyGuestRegionWrite(Address, Size);
}

void WinObserveRenderWrites(const uint8_t* Mem) {
    if (!WinThreadEpochReuse || WinThreadObservedMem == Mem) return;
    if (ObserverInstallerHook) ObserverInstallerHook(const_cast<uint8_t*>(Mem), ObserverTrampoline, nullptr);
    WinThreadObservedMem = Mem;
}

bool WinCollectedThisEpoch(const uint8_t* Mem, uint64_t First, uint64_t Last) {
    if (!WinThreadEpochReuse || Mem != WinThreadObservedMem) return false;
    for (uint64_t Page = First; Page <= Last; ++Page) {
        if (WinPageEpoch[Page] != WinCurrentEpoch) return false;
    }
    ++WinReusedCount;
    return true;
}

static bool CollectPages(const uint8_t* Mem, uint64_t First, uint64_t Last) {
    WinWrittenBuffer.resize(size_t(Last - First + 1u));
    ULONG_PTR Count = WinWrittenBuffer.size();
    DWORD Granularity = 0u;
    ++WinQueriesCount;
    if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, const_cast<uint8_t*>(Mem) + First * WritePageSize,
                      SIZE_T((Last - First + 1u) * WritePageSize), WinWrittenBuffer.data(), &Count,
                      &Granularity) != 0) {
        return false;
    }
    if (Count > 0u) {
        ++WinCurrentGeneration;
        ++WinRangeRevision;
        for (ULONG_PTR I = 0u; I < Count; ++I) {
            const size_t Page = size_t((static_cast<const uint8_t*>(WinWrittenBuffer[I]) - Mem) / WritePageSize);
            WinPageGeneration[Page] = WinCurrentGeneration;
            WinPageCollected[Page / 64u] |= 1ull << (Page % 64u);
        }
    }
    for (uint64_t Page = First; Page <= Last; ++Page) WinPageEpoch[Page] = WinCurrentEpoch;
    return true;
}

bool WinCollectBatchPages(const uint8_t* Mem, uint64_t First, uint64_t Last) {
    const uint64_t Window = WindowPages();
    if (WinThreadEpochReuse && Mem == WinThreadObservedMem) {
        const uint64_t WinFirst = First & ~(Window - 1u);
        const uint64_t WinLast = std::min<uint64_t>(Last | (Window - 1u), WinPageEpoch.size() - 1u);
        if ((WinFirst != First || WinLast != Last) && CollectPages(Mem, WinFirst, WinLast)) return true;
    }
    return CollectPages(Mem, First, Last);
}

uint64_t WinNewestGeneration(uint64_t First, uint64_t Last) {
    uint32_t Gen = 0u;
    for (uint64_t Page = First; Page <= Last; ++Page) Gen = std::max(Gen, WinPageGeneration[Page]);
    return Gen;
}

static bool Memoizable(const uint8_t* Mem, uint32_t Addr, uint32_t Size) {
    return WinThreadEpochReuse && Mem == WinThreadObservedMem &&
           (uint64_t(Addr) + Size - 1u) / WritePageSize - Addr / WritePageSize >= 15u;
}

bool WinLookupMemoized(const uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t& OutGen) {
    if (!Memoizable(Mem, Addr, Size)) return false;
    const auto It = WinRangeGenerations.find((uint64_t(Addr) << 32) | Size);
    if (It == WinRangeGenerations.end() || It->second.Revision != WinRangeRevision) return false;
    OutGen = It->second.Generation;
    ++WinRangeHitsCount;
    ++WinReusedCount;
    return true;
}

void WinRememberRange(const uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Generation) {
    if (Generation != WriteUntracked && Memoizable(Mem, Addr, Size)) {
        WinRangeGenerations[(uint64_t(Addr) << 32) | Size] = {WinRangeRevision.load(std::memory_order_relaxed),
                                                              Generation};
    }
}

} // namespace Detail

void NotifyGuestRegionWrite(uint32_t Address, uint32_t Size) noexcept {
    if (Size == 0u) return;
    std::lock_guard Guard(Detail::WinWatchLock);
    ++Detail::WinRangeRevision;
    if (Detail::WinPageEpoch.empty()) return;
    const uint64_t Last =
        std::min<uint64_t>((uint64_t(Address) + Size - 1u) / Detail::WritePageSize, Detail::WinPageEpoch.size() - 1u);
    for (uint64_t Page = Address / Detail::WritePageSize; Page <= Last; ++Page) Detail::WinPageEpoch[Page] = 0u;
}

void WriteWatchBeginBatch() {
    if (!Detail::WriteWatchReuseEnabled()) return;
    Detail::ThreadWatchBatchId = Detail::GlobalWatchBatchId.fetch_add(1u, std::memory_order_relaxed) + 1u;
    Detail::WinThreadEpochReuse = true;
    std::lock_guard Guard(Detail::WinWatchLock);
    Detail::WinRangeGenerations.clear();
    if (++Detail::WinCurrentEpoch == 0u) Detail::WinCurrentEpoch = 1u;
}

uint64_t WriteQueryCount() {
    std::lock_guard Guard(Detail::WinWatchLock);
    return Detail::WinQueriesCount;
}

WriteWatchStats GetWriteWatchStats() {
    std::lock_guard Guard(Detail::WinWatchLock);
    return {Detail::WinChecksCount, Detail::WinQueriesCount, Detail::WinReusedCount, Detail::WinRangeHitsCount};
}

} // namespace SplatPortEngine::Renderer::Gx2

#endif
