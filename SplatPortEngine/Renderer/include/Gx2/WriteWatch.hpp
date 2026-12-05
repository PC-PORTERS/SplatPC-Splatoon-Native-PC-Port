#pragma once

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

inline constexpr uint64_t WriteUntracked = ~0ull;

struct WriteRange {
    uint32_t Address{0};
    uint32_t Size{0};
    uint64_t Generation{0};
};

struct WriteWatchStats {
    uint64_t Ranges{0};
    uint64_t Queries{0};
    uint64_t Reused{0};
    uint64_t RangeHits{0};
};

uint64_t WriteGeneration(const uint8_t* Mem, uint32_t Addr, uint32_t Size);
void WriteGenerations(const uint8_t* Mem, WriteRange* Ranges, uint32_t Count);
uint64_t WriteQueryCount();

void WriteWatchBeginBatch();
void WriteWatchEndBatch();
uint64_t WriteWatchBatchId();
WriteWatchStats GetWriteWatchStats();

bool WriteWatchWrittenPages(const uint8_t* Mem, uint64_t Size, std::vector<uint64_t>& Pages);
bool WriteWatchPending(const uint8_t* Mem, uint32_t Addr, uint32_t Size);

using WriteReplayCheckFn = bool (*)();
using WriteObserverInstallerFn = void (*)(uint8_t* Mem, void (*Callback)(uint32_t, uint32_t, void*) noexcept,
                                          void* User);
void SetWriteWatchHooks(WriteReplayCheckFn ReplayCheck, WriteObserverInstallerFn ObserverInstaller);
void NotifyGuestRegionWrite(uint32_t Address, uint32_t Size) noexcept;
void EnableGuestWriteTracking(bool Enabled = true) noexcept;
bool GuestWriteTrackingEnabled() noexcept;
uint64_t GuestWriteGeneration(uint32_t Addr, uint32_t Size) noexcept;

} // namespace SplatPortEngine::Renderer::Gx2
