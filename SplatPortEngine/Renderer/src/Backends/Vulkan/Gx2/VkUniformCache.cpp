#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/GuestCachePrune.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstring>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct UniformSpanKey {
    const uint8_t* Mem{nullptr};
    uint32_t Addr{0};
    uint32_t Size{0};
    VkDeviceSize Bytes{0};
    bool operator==(const UniformSpanKey& Other) const = default;
};

struct UniformSpanKeyHash {
    size_t operator()(const UniformSpanKey& K) const noexcept {
        return size_t(
            Utils::Avalanche64((uint64_t(K.Addr) << 32) ^ K.Size ^ (uint64_t(K.Bytes) << 17) ^ uintptr_t(K.Mem)));
    }
};

struct CachedUboSpan {
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    ::SplatPortEngine::Renderer::Vulkan::SlabAlloc Slab{};
    uint64_t Written{0};
    uint64_t Hash{0};
    uint64_t ReservedSerial{0};
    uint64_t VerifiedBatch{0};
    uint64_t Epoch{0};
    uint64_t InvalidateStamp{0};
    uint64_t WriteGen{0};
    uint16_t StableHits{0};
    uint8_t Reuploads{0};
    uint8_t StableEpochs{0};
    bool Valid{false};
};

namespace UboCacheDetail {
struct UboMruSlot {
    UniformSpanKey Key{};
    CachedUboSpan* Entry{nullptr};
};

std::unordered_map<UniformSpanKey, CachedUboSpan, UniformSpanKeyHash> Spans;
std::array<UboMruSlot, 512> Mru{};
UniformSpanKey LastKey{};
CachedUboSpan* LastEntry{nullptr};
uint64_t Chunk{0};
BlockInvalidationTable Invalidations;
} // namespace UboCacheDetail

::SplatPortEngine::Renderer::Vulkan::UploadSpan UploadGuestUniformBlock(uint8_t* Mem, uint32_t Addr, uint32_t Size,
                                                                        VkDeviceSize Bytes, VkDeviceSize Align,
                                                                        const uint8_t* OverrideSrc) {
    PerfScope Scope(PerfSlot::Uniform);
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
    const uint64_t Written = WriteGeneration(Mem, Addr, Size);
    const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
    const bool Untracked = (Written == WriteUntracked);
    const uint64_t Serial = Vk::GetRecordingSerial();
    const uint64_t BatchId = (Untracked && !HasPendingStreamouts()) ? WriteWatchBatchId() : 0u;
    const size_t MruIdx =
        (uint64_t(Addr >> 4) ^ (uint64_t(Size) << 5) ^ (uint64_t(Bytes) << 15) ^ (uintptr_t(Mem) >> 4)) & 511u;

    CachedUboSpan* Cached = nullptr;
    if (UboCacheDetail::Mru[MruIdx].Entry && UboCacheDetail::Mru[MruIdx].Key == Key) {
        Cached = UboCacheDetail::Mru[MruIdx].Entry;
    } else if (UboCacheDetail::LastEntry && UboCacheDetail::LastKey == Key) {
        Cached = UboCacheDetail::LastEntry;
        UboCacheDetail::Mru[MruIdx] = {Key, Cached};
    } else if (const auto It = UboCacheDetail::Spans.find(Key); It != UboCacheDetail::Spans.end()) {
        Cached = &It->second;
        UboCacheDetail::LastKey = Key;
        UboCacheDetail::LastEntry = Cached;
        UboCacheDetail::Mru[MruIdx] = {Key, Cached};
    }

    bool Unchanged = false;
    bool HasHash = false;
    uint64_t Hash = 0;
    const uint64_t Stamp = UboCacheDetail::Invalidations.QueryStamp(Addr, Size);
    const bool TrackWrites = Untracked && ::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled();
    const uint64_t WriteGen = TrackWrites ? ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(Addr, Size) : 0u;
    const bool StaticReady =
        TrackWrites && Cached && Cached->Valid && Cached->Slab && Cached->Reuploads == 0u && Cached->StableEpochs >= 2u;
    if (Cached && Cached->Valid) {
        if (!Untracked) {
            Unchanged = (Written <= Cached->Written && Cached->InvalidateStamp == Stamp);
        } else if (StaticReady && Cached->InvalidateStamp == Stamp && Cached->WriteGen == WriteGen) {
            Unchanged = true;
            Cached->Epoch = Epoch;
        } else if (BatchId != 0u && Cached->VerifiedBatch == BatchId && Cached->InvalidateStamp == Stamp &&
                   (!StaticReady || Cached->WriteGen == WriteGen)) {
            Unchanged = true;
            HasHash = true;
            Hash = Cached->Hash;
        } else {
            Hash = Utils::HashBytes(Mem + Addr, Size);
            HasHash = true;
            if (Hash == Cached->Hash) {
                Unchanged = true;
                if (Cached->Epoch != Epoch && Cached->StableEpochs < 255u) ++Cached->StableEpochs;
                Cached->VerifiedBatch = BatchId;
                Cached->InvalidateStamp = Stamp;
                Cached->WriteGen = WriteGen;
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
        RecordPerfBytes(PerfBytes::UniformBlock, Size);
        ++Counters().UniformBufferUploads;
    }
    std::memcpy(Span.Data, Mem + Addr, Size);
    if (Bytes > Size) std::memset(Span.Data + Size, 0, Bytes - Size);
    if (Span.ChunkId) {
        if (UboCacheDetail::Chunk != Span.ChunkId) {
            UboCacheDetail::Chunk = Span.ChunkId;
            if (UboCacheDetail::Spans.size() > 4096u) {
                PruneStaleGuestBufferCache(UboCacheDetail::Spans, UboCacheDetail::Mru, UboCacheDetail::LastKey,
                                           UboCacheDetail::LastEntry, Epoch,
                                           [](const CachedUboSpan& Entry) { return Entry.ReservedSerial; });
                Cached = nullptr;
            }
        }
        if (!Cached) Cached = &UboCacheDetail::Spans[Key];
        if (Untracked && !HasHash) Hash = Utils::HashBytes(Mem + Addr, Size);
        Cached->Span = Span;
        if (Cached->Valid && Cached->Reuploads < 255u) ++Cached->Reuploads;
        Cached->StableHits = 0u;
        Cached->StableEpochs = 0u;
        Cached->Written = Written;
        Cached->Hash = Hash;
        Cached->ReservedSerial = Serial;
        Cached->VerifiedBatch = BatchId;
        Cached->Epoch = Epoch;
        Cached->InvalidateStamp = Stamp;
        Cached->WriteGen = WriteGen;
        Cached->Valid = true;
        UboCacheDetail::LastKey = Key;
        UboCacheDetail::LastEntry = Cached;
        UboCacheDetail::Mru[MruIdx] = {Key, Cached};
    }
    return Span;
}

void InvalidateUniformCache(uint32_t Addr, uint32_t Size) {
    UboCacheDetail::Invalidations.Invalidate(Addr, Size);
    ++State().UboInvalidationGen;
}

void ResetUniformSpanCache() {
    for (auto& [Key, Entry] : UboCacheDetail::Spans) {
        ::SplatPortEngine::Renderer::Vulkan::FreeBufferSlab(Entry.Slab, Entry.ReservedSerial);
    }
    UboCacheDetail::Spans.clear();
    UboCacheDetail::Mru.fill({});
    UboCacheDetail::LastKey = {};
    UboCacheDetail::LastEntry = nullptr;
    UboCacheDetail::Chunk = 0;
    UboCacheDetail::Invalidations.Reset();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
