#pragma once

#include "Gx2/WriteWatch.hpp"

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2::Detail {

inline constexpr uint64_t WritePageSize = 4096u;

extern std::atomic<uint64_t> GlobalWatchBatchId;
extern thread_local uint64_t ThreadWatchBatchId;
extern WriteReplayCheckFn ReplayCheckHook;
extern WriteObserverInstallerFn ObserverInstallerHook;

bool WriteWatchReuseEnabled();
void RecordGuestRegionWrite(uint32_t Address, uint32_t Size) noexcept;

#if defined(_WIN32)
struct RangeGeneration {
    uint64_t Revision{0};
    uint64_t Generation{0};
};

struct FastRangeMru {
    const uint8_t* Mem{nullptr};
    uint32_t Addr{0};
    uint32_t Size{0};
    uint64_t Revision{~0ull};
    uint32_t Epoch{~0u};
    uint64_t Generation{0};
};

extern std::mutex WinWatchLock;
extern const uint8_t* WinWatchedMem;
extern std::vector<uint32_t> WinPageGeneration;
extern std::vector<uint64_t> WinPageCollected;
extern std::vector<uint32_t> WinPageEpoch;
extern uint64_t WinQueriesCount;
extern uint64_t WinChecksCount;
extern uint64_t WinReusedCount;
extern uint64_t WinRangeHitsCount;
extern std::unordered_map<uint64_t, RangeGeneration> WinRangeGenerations;
extern std::atomic<uint64_t> WinRangeRevision;
extern std::atomic<uint32_t> WinCurrentEpoch;
extern thread_local bool WinThreadEpochReuse;
extern thread_local const uint8_t* WinThreadObservedMem;
extern thread_local FastRangeMru WinThreadFastMru[16];

bool WinTrackingDisabled();
void WinSelectArena(const uint8_t* Mem);
void WinObserveRenderWrites(const uint8_t* Mem);
bool WinCollectedThisEpoch(const uint8_t* Mem, uint64_t First, uint64_t Last);
bool WinCollectBatchPages(const uint8_t* Mem, uint64_t First, uint64_t Last);
uint64_t WinNewestGeneration(uint64_t First, uint64_t Last);
bool WinLookupMemoized(const uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t& OutGen);
void WinRememberRange(const uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Generation);
#endif

} // namespace SplatPortEngine::Renderer::Gx2::Detail
