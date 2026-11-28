#if defined(_WIN32)

#include "Core/Gx2/WriteWatchDetail.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <memory>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {
std::vector<WriteRange*> PendingRanges;
} // namespace Detail

uint64_t WriteGeneration(const uint8_t* Mem, uint32_t Addr, uint32_t Size) {
    if (!Mem || Size == 0u) return 0u;
    if (uint64_t(Addr) + Size > (1ull << 32) || Detail::WinTrackingDisabled()) return WriteUntracked;

    const uint64_t CurRev = Detail::WinRangeRevision.load(std::memory_order_relaxed);
    const uint32_t CurEpoch = Detail::WinCurrentEpoch.load(std::memory_order_relaxed);
    const size_t Slot = ((Addr >> 4) ^ Size) & 15u;
    auto& Fast = Detail::WinThreadFastMru[Slot];
    if (Detail::WinThreadEpochReuse && Fast.Mem == Mem && Fast.Addr == Addr && Fast.Size == Size &&
        Fast.Revision == CurRev && Fast.Epoch == CurEpoch) {
        return Fast.Generation;
    }

    const uint64_t First = Addr / Detail::WritePageSize;
    const uint64_t Last = (uint64_t(Addr) + Size - 1u) / Detail::WritePageSize;
    Detail::WinObserveRenderWrites(Mem);
    std::lock_guard Guard(Detail::WinWatchLock);
    Detail::WinSelectArena(Mem);
    ++Detail::WinChecksCount;

    if (Detail::ReplayCheckHook && Detail::ReplayCheckHook()) return Detail::WinNewestGeneration(First, Last);

    uint64_t Gen = 0u;
    if (Detail::WinLookupMemoized(Mem, Addr, Size, Gen)) {
        if (Detail::WinThreadEpochReuse) Fast = {Mem, Addr, Size, CurRev, CurEpoch, Gen};
        return Gen;
    }
    const bool Tracked =
        Detail::WinCollectedThisEpoch(Mem, First, Last) || Detail::WinCollectBatchPages(Mem, First, Last);
    Gen = Tracked ? Detail::WinNewestGeneration(First, Last) : WriteUntracked;
    Detail::WinRememberRange(Mem, Addr, Size, Gen);
    if (Detail::WinThreadEpochReuse) Fast = {Mem, Addr, Size, CurRev, CurEpoch, Gen};
    return Gen;
}

void WriteGenerations(const uint8_t* Mem, WriteRange* Ranges, uint32_t Count) {
    if (!Ranges || Count == 0u) return;
    const uint64_t CurRev = Detail::WinRangeRevision.load(std::memory_order_relaxed);
    const uint32_t CurEpoch = Detail::WinCurrentEpoch.load(std::memory_order_relaxed);
    if (Detail::WinThreadEpochReuse && Mem) {
        uint32_t Hits = 0u;
        for (uint32_t I = 0u; I < Count; ++I) {
            auto& R = Ranges[I];
            const auto& Fast = Detail::WinThreadFastMru[((R.Address >> 4) ^ R.Size) & 15u];
            if (Fast.Mem == Mem && Fast.Addr == R.Address && Fast.Size == R.Size && Fast.Revision == CurRev &&
                Fast.Epoch == CurEpoch) {
                R.Generation = Fast.Generation;
                ++Hits;
            }
        }
        if (Hits == Count) return;
    }

    if (Mem) Detail::WinObserveRenderWrites(Mem);
    std::lock_guard Guard(Detail::WinWatchLock);
    if (Mem) Detail::WinSelectArena(Mem);
    if (Mem && Detail::ReplayCheckHook && Detail::ReplayCheckHook()) {
        for (uint32_t I = 0u; I < Count; ++I) {
            auto& R = Ranges[I];
            R.Generation =
                (R.Size == 0u) ? 0u
                : (uint64_t(R.Address) + R.Size > (1ull << 32) || Detail::WinTrackingDisabled())
                    ? WriteUntracked
                    : Detail::WinNewestGeneration(R.Address / Detail::WritePageSize,
                                                  (uint64_t(R.Address) + R.Size - 1u) / Detail::WritePageSize);
        }
        return;
    }

    Detail::PendingRanges.clear();
    for (uint32_t I = 0u; I < Count; ++I) {
        auto& R = Ranges[I];
        R.Generation = 0u;
        if (!Mem || R.Size == 0u) continue;
        if (uint64_t(R.Address) + R.Size > (1ull << 32) || Detail::WinTrackingDisabled()) {
            R.Generation = WriteUntracked;
            continue;
        }
        ++Detail::WinChecksCount;
        if (!Detail::WinLookupMemoized(Mem, R.Address, R.Size, R.Generation)) Detail::PendingRanges.push_back(&R);
    }
    if (Detail::PendingRanges.empty()) return;

    std::sort(Detail::PendingRanges.begin(), Detail::PendingRanges.end(),
              [](const WriteRange* A, const WriteRange* B) { return A->Address < B->Address; });
    for (size_t FirstIdx = 0u; FirstIdx < Detail::PendingRanges.size();) {
        const auto* First = Detail::PendingRanges[FirstIdx];
        const uint64_t FirstPage = First->Address / Detail::WritePageSize;
        uint64_t LastPage = (uint64_t(First->Address) + First->Size - 1u) / Detail::WritePageSize;
        size_t EndIdx = FirstIdx + 1u;
        while (EndIdx < Detail::PendingRanges.size() &&
               Detail::PendingRanges[EndIdx]->Address / Detail::WritePageSize <= LastPage + 1u) {
            LastPage = std::max(LastPage, (uint64_t(Detail::PendingRanges[EndIdx]->Address) +
                                           Detail::PendingRanges[EndIdx]->Size - 1u) /
                                              Detail::WritePageSize);
            ++EndIdx;
        }
        const bool Tracked = Detail::WinCollectedThisEpoch(Mem, FirstPage, LastPage) ||
                             Detail::WinCollectBatchPages(Mem, FirstPage, LastPage);
        for (size_t I = FirstIdx; I < EndIdx; ++I) {
            auto& R = *Detail::PendingRanges[I];
            R.Generation =
                Tracked ? Detail::WinNewestGeneration(R.Address / Detail::WritePageSize,
                                                      (uint64_t(R.Address) + R.Size - 1u) / Detail::WritePageSize)
                        : WriteUntracked;
            Detail::WinRememberRange(Mem, R.Address, R.Size, R.Generation);
            if (Detail::WinThreadEpochReuse) {
                Detail::WinThreadFastMru[((R.Address >> 4) ^ R.Size) & 15u] = {Mem,    R.Address, R.Size,
                                                                               CurRev, CurEpoch,  R.Generation};
            }
        }
        FirstIdx = EndIdx;
    }
}

bool WriteWatchPending(const uint8_t* Mem, uint32_t Addr, uint32_t Size) {
    if (!Mem || Size == 0u) return false;
    const uint64_t First = Addr / Detail::WritePageSize;
    const uint64_t Last = (uint64_t(Addr) + Size - 1u) / Detail::WritePageSize;
    std::vector<void*> Pages(size_t(Last - First + 1u));
    ULONG_PTR Count = Pages.size();
    DWORD Granularity = 0u;
    if (GetWriteWatch(0u, const_cast<uint8_t*>(Mem) + First * Detail::WritePageSize,
                      SIZE_T((Last - First + 1u) * Detail::WritePageSize), Pages.data(), &Count, &Granularity) != 0) {
        return false;
    }
    return Count != 0u;
}

bool WriteWatchWrittenPages(const uint8_t* Mem, uint64_t Size, std::vector<uint64_t>& Pages) {
    const uint64_t PageCount = (Size + Detail::WritePageSize - 1u) / Detail::WritePageSize;
    Pages.assign(size_t((PageCount + 63u) / 64u), 0u);
    if (!Mem || Size == 0u) return false;

    constexpr uint64_t SlicePages = uint64_t(1) << 16;
    auto Written = std::make_unique_for_overwrite<void*[]>(static_cast<size_t>(std::min(PageCount, SlicePages)));
    for (uint64_t First = 0u; First < PageCount; First += SlicePages) {
        const uint64_t Slice = std::min(SlicePages, PageCount - First);
        ULONG_PTR Count = static_cast<ULONG_PTR>(Slice);
        DWORD Granularity = 0u;
        if (GetWriteWatch(0u, const_cast<uint8_t*>(Mem) + First * Detail::WritePageSize,
                          SIZE_T(Slice * Detail::WritePageSize), Written.get(), &Count, &Granularity) != 0) {
            return false;
        }
        for (ULONG_PTR I = 0u; I < Count; ++I) {
            const uint64_t Page = uint64_t(static_cast<const uint8_t*>(Written[I]) - Mem) / Detail::WritePageSize;
            if (Page < PageCount) Pages[Page / 64u] |= 1ull << (Page % 64u);
        }
    }
    std::lock_guard Guard(Detail::WinWatchLock);
    if (Mem == Detail::WinWatchedMem) {
        const size_t Words = std::min(Pages.size(), Detail::WinPageCollected.size());
        for (size_t W = 0u; W < Words; ++W) Pages[W] |= Detail::WinPageCollected[W];
        if ((PageCount % 64u) != 0u && Words == Pages.size()) Pages.back() &= (1ull << (PageCount % 64u)) - 1u;
    }
    return true;
}

} // namespace SplatPortEngine::Renderer::Gx2

#endif
