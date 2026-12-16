#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/FlatUboSpanTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace UboCacheDetail {
struct UboMruSlot {
    UniformSpanKey Key{};
    CachedUboSpan* Entry{nullptr};
};

// 2-way set fits cleanly in a single 64-byte cache line (2 * 32 bytes).
struct alignas(64) UboMruSet {
    UboMruSlot Ways[2]{};
};

FlatUboSpanTable Spans;
std::array<UboMruSet, 256> Mru{};
UniformSpanKey LastKey{};
CachedUboSpan* LastEntry{nullptr};
uint64_t Chunk{0};
BlockInvalidationTable Invalidations;

inline void ResetLookupCaches() {
    Mru.fill({});
    LastKey = {};
    LastEntry = nullptr;
}
} // namespace UboCacheDetail

::SplatPortEngine::Renderer::Vulkan::UploadSpan UploadGuestUniformBlock(uint8_t* Mem, uint32_t Addr, uint32_t Size,
                                                                        VkDeviceSize Bytes, VkDeviceSize Align,
                                                                        const uint8_t* OverrideSrc) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Uniform);
    if (OverrideSrc) {
        const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
            ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Bytes, Align);
        if (!Span.Data) return {};
        std::memcpy(Span.Data, OverrideSrc, Size);
        if (Bytes > Size) std::memset(Span.Data + Size, 0, Bytes - Size);
        ++Counters().UniformBufferUploads;
        return Span;
    }

    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    const UniformSpanKey Key{Mem, Addr, Size, Bytes};
    const uint64_t KeyHash = FlatUboSpanTable::HashKey(Key);
    const uint64_t Written = Renderer::Gx2::WriteGeneration(Mem, Addr, Size);
    const uint64_t Epoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    const bool Untracked = (Written == Renderer::Gx2::WriteUntracked);
    const uint64_t Serial = Vk::GetRecordingSerial();
    auto& Set = UboCacheDetail::Mru[(KeyHash >> 7) & 255u];

    CachedUboSpan* Cached = nullptr;
    if (UboCacheDetail::LastEntry && UboCacheDetail::LastKey == Key) {
        Cached = UboCacheDetail::LastEntry;
    } else if (Set.Ways[0].Entry && Set.Ways[0].Key == Key) {
        Cached = Set.Ways[0].Entry;
    } else if (Set.Ways[1].Entry && Set.Ways[1].Key == Key) {
        Cached = Set.Ways[1].Entry;
    } else if (CachedUboSpan* Found = UboCacheDetail::Spans.Find(Key, KeyHash)) {
        Cached = Found;
        UboCacheDetail::LastKey = Key;
        UboCacheDetail::LastEntry = Cached;
        Set.Ways[1] = Set.Ways[0];
        Set.Ways[0] = {Key, Cached};
    }

    bool Unchanged = false;
    bool HasHash = false;
    uint64_t Hash = 0;
    uint64_t Stamp = 0;
    bool HasStamp = false;
    uint64_t BatchId = 0;
    bool HasBatchId = false;
    uint64_t WriteGen = 0;
    bool HasWriteGen = false;
    const bool TrackWrites = Untracked && ::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled();

    auto GetStamp = [&]() -> uint64_t {
        if (!HasStamp) {
            Stamp = UboCacheDetail::Invalidations.QueryStamp(Addr, Size);
            HasStamp = true;
        }
        return Stamp;
    };
    auto GetBatchId = [&]() -> uint64_t {
        if (!HasBatchId) {
            BatchId = (Untracked && !HasPendingStreamouts()) ? Renderer::Gx2::WriteWatchBatchId() : 0u;
            HasBatchId = true;
        }
        return BatchId;
    };
    auto GetWriteGen = [&]() -> uint64_t {
        if (!HasWriteGen) {
            WriteGen = TrackWrites ? ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(Addr, Size) : 0u;
            HasWriteGen = true;
        }
        return WriteGen;
    };

    if (Cached && Cached->Valid) {
        const uint64_t CurStamp = GetStamp();
        const bool StaticReady = TrackWrites && Cached->Slab && Cached->Reuploads == 0u && Cached->StableEpochs >= 2u;
        if (!Untracked) {
            Unchanged = (Written <= Cached->Written && Cached->InvalidateStamp == CurStamp);
        } else if (StaticReady && Cached->InvalidateStamp == CurStamp && Cached->WriteGen == GetWriteGen()) {
            Unchanged = true;
            Cached->Epoch = Epoch;
        } else if (!StaticReady && GetBatchId() != 0u && Cached->VerifiedBatch == BatchId &&
                   Cached->InvalidateStamp == CurStamp) {
            Unchanged = true;
            HasHash = true;
            Hash = Cached->Hash;
        } else {
            Hash = Utils::HashBytes(Mem + Addr, Size);
            HasHash = true;
            if (Hash == Cached->Hash) {
                Unchanged = true;
                if (Cached->Epoch != Epoch && Cached->StableEpochs < 255u) ++Cached->StableEpochs;
                Cached->VerifiedBatch = GetBatchId();
                Cached->InvalidateStamp = CurStamp;
                if (TrackWrites && Cached->Reuploads == 0u) Cached->WriteGen = GetWriteGen();
            }
        }
        if (Unchanged) {
            if (Cached->Slab) {
                Cached->ReservedSerial = Serial;
                Cached->Epoch = Epoch;
                return {Cached->Slab.Buffer, Cached->Slab.Offset, Bytes, nullptr, UINT64_MAX};
            }
            const bool RingAlive = (Cached->ReservedSerial == Serial) || Vk::KeepUploadSpanAlive(Cached->Span);
            if (!RingAlive || Cached->StableHits >= 16u) {
                Cached->Slab = Vk::AllocateBufferSlab(Mem + Addr, Size, Bytes, Align);
                if (Cached->Slab) {
                    Cached->Span = {Cached->Slab.Buffer, Cached->Slab.Offset, Bytes, nullptr, UINT64_MAX};
                    Cached->ReservedSerial = Serial;
                    Cached->Epoch = Epoch;
                    return Cached->Span;
                }
            }
            if (RingAlive) {
                ++Cached->StableHits;
                Cached->ReservedSerial = Serial;
                Cached->Epoch = Epoch;
                return Cached->Span;
            }
        }
    }

    if (Cached && Cached->Slab) Vk::FreeBufferSlab(Cached->Slab, Cached->ReservedSerial);
    const Vk::UploadSpan Span = Vk::AllocateUpload(Bytes, Align);
    if (!Span.Data) return {};
    if (!Unchanged) {
        Renderer::Gx2::RecordPerfBytes(Renderer::Gx2::PerfBytes::UniformBlock, Size);
        ++Counters().UniformBufferUploads;
    }
    std::memcpy(Span.Data, Mem + Addr, Size);
    if (Bytes > Size) std::memset(Span.Data + Size, 0, Bytes - Size);
    if (Span.ChunkId) {
        if (UboCacheDetail::Chunk != Span.ChunkId) {
            UboCacheDetail::Chunk = Span.ChunkId;
            if (UboCacheDetail::Spans.Size() > 4096u) {
                UboCacheDetail::Spans.Prune(Epoch);
                UboCacheDetail::ResetLookupCaches();
                Cached = nullptr;
            }
        }
        if (!Cached) {
            bool Rehashed = false;
            Cached = UboCacheDetail::Spans.FindOrInsert(Key, KeyHash, Rehashed);
            if (Rehashed) UboCacheDetail::ResetLookupCaches();
        }
        if (Untracked && !HasHash) Hash = Utils::HashBytes(Mem + Addr, Size);
        Cached->Span = Span;
        const bool WasValid = Cached->Valid;
        if (WasValid && Cached->Reuploads < 255u) ++Cached->Reuploads;
        Cached->StableHits = 0u;
        Cached->StableEpochs = 0u;
        Cached->Written = Written;
        Cached->Hash = Hash;
        Cached->ReservedSerial = Serial;
        Cached->VerifiedBatch = GetBatchId();
        Cached->InvalidateStamp = GetStamp();
        Cached->WriteGen = (TrackWrites && (!WasValid || Cached->Reuploads == 0u)) ? GetWriteGen() : 0u;
        Cached->Epoch = Epoch;
        Cached->Valid = true;
        UboCacheDetail::LastKey = Key;
        UboCacheDetail::LastEntry = Cached;
        Set.Ways[1] = Set.Ways[0];
        Set.Ways[0] = {Key, Cached};
    }
    return Span;
}

void InvalidateUniformCache(uint32_t Addr, uint32_t Size) {
    UboCacheDetail::Invalidations.Invalidate(Addr, Size);
    ++State().UboInvalidationGen;
}

void ResetUniformSpanCache() {
    UboCacheDetail::Spans.Clear();
    UboCacheDetail::ResetLookupCaches();
    UboCacheDetail::Chunk = 0;
    UboCacheDetail::Invalidations.Reset();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
