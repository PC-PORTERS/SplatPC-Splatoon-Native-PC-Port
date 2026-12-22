#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/FlatVertexBufferTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace VertexCacheDetail {
namespace Vk = ::SplatPortEngine::Renderer::Vulkan;

struct VboMruSlot {
    VertexKey Key{};
    CachedVertexBuffer* Entry{nullptr};
};

FlatVertexBufferTable Buffers;
std::array<VboMruSlot, 1024> Mru{};
VertexKey LastKey{};
CachedVertexBuffer* LastEntry{nullptr};
uint64_t VertexClock{0};
uint64_t PruneEpoch{0};
BlockInvalidationTable Invalidations;

inline void ResetLookupCaches() {
    Mru.fill({});
    LastKey = {};
    LastEntry = nullptr;
}
} // namespace VertexCacheDetail

VboSlice CachedVertexBufferSlice(uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Written, uint32_t Stride) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    const uint64_t Epoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    if (VertexCacheDetail::Buffers.Size() > 2048u && Epoch >= VertexCacheDetail::PruneEpoch + 120u) {
        VertexCacheDetail::PruneEpoch = Epoch;
        const size_t Freed = VertexCacheDetail::Buffers.Prune(Epoch);
        VertexCacheDetail::ResetLookupCaches();
        if (Freed > 0u) ++State().VertexInvalidationGen;
    }
    const uint64_t Padding =
        std::max<uint64_t>(16u, std::min<uint64_t>(Stride, Vk::GetCaps().Limits.maxVertexInputBindingStride));
    const uint64_t StorageSize = uint64_t(Size) + Padding;
    const VertexKey Key{Mem, Addr, Size};
    const size_t MruIdx = (uint64_t(Addr >> 4) ^ (uint64_t(Size) << 5) ^ (uintptr_t(Mem) >> 4)) & 1023u;
    CachedVertexBuffer* Entry = nullptr;
    if (VertexCacheDetail::Mru[MruIdx].Entry && VertexCacheDetail::Mru[MruIdx].Key == Key) {
        Entry = VertexCacheDetail::Mru[MruIdx].Entry;
    } else if (VertexCacheDetail::LastEntry && VertexCacheDetail::LastKey == Key) {
        Entry = VertexCacheDetail::LastEntry;
        VertexCacheDetail::Mru[MruIdx] = {Key, Entry};
    } else {
        const uint64_t KeyHash = FlatVertexBufferTable::HashKey(Key);
        bool Rehashed = false;
        Entry = VertexCacheDetail::Buffers.Find(Key, KeyHash);
        if (!Entry) Entry = VertexCacheDetail::Buffers.FindOrInsert(Key, KeyHash, Rehashed);
        if (Rehashed) VertexCacheDetail::ResetLookupCaches();
        VertexCacheDetail::LastKey = Key;
        VertexCacheDetail::LastEntry = Entry;
        VertexCacheDetail::Mru[MruIdx] = {Key, Entry};
    }
    auto& B = *Entry;
    B.LastUse = ++VertexCacheDetail::VertexClock;

    const bool Untracked = (Written == Renderer::Gx2::WriteUntracked);
    const uint64_t Stamp = VertexCacheDetail::Invalidations.QueryStamp(Addr, Size);
    const bool TrackWrites = Untracked && ::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled();
    const uint64_t WriteGen = TrackWrites ? ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(Addr, Size) : 0u;
    const bool StaticReady = TrackWrites && !B.UsesSpan && B.Slab && B.Reuploads == 0u && B.StableEpochs >= 2u;
    bool Hit = false;
    bool HasHash = false;
    uint64_t Content = 0;
    if (B.Valid && ((B.UsesSpan && B.Span.Size >= StorageSize) || (!B.UsesSpan && B.Slab.AlignedSize >= StorageSize))) {
        if (Untracked) {
            if (B.Epoch == Epoch && B.InvalidateStamp == Stamp && (!StaticReady || B.WriteGen == WriteGen)) {
                Hit = true;
            } else if (StaticReady && B.InvalidateStamp == Stamp && B.WriteGen == WriteGen) {
                B.Epoch = Epoch;
                Hit = true;
            } else {
                Content = Utils::HashBytes(Mem + Addr, Size);
                HasHash = true;
                if (Content == B.Hash) {
                    if (B.Epoch != Epoch && B.StableEpochs < 255u) ++B.StableEpochs;
                    B.Epoch = Epoch;
                    B.InvalidateStamp = Stamp;
                    B.WriteGen = WriteGen;
                    Hit = true;
                }
            }
        } else {
            Hit = Written <= B.Written && B.InvalidateStamp == Stamp;
        }
    }
    if (Hit && B.UsesSpan && !Vk::KeepUploadSpanAlive(B.Span)) Hit = false;
    if (Hit) {
        B.Epoch = Epoch;
        B.LastSerial = Vk::GetRecordingSerial();
        const bool Trusted = TrackWrites && !B.UsesSpan && B.Slab && B.Reuploads == 0u && B.StableEpochs >= 2u &&
                             B.InvalidateStamp == Stamp && B.WriteGen == WriteGen;
        return {B.UsesSpan ? B.Span.BufferHandle : B.Slab.Buffer, B.UsesSpan ? B.Span.Offset : B.Slab.Offset, Size,
                B.UsesSpan ? B.Span.ChunkId : 0u, Trusted};
    }

    Renderer::Gx2::RecordPerfBytes(Renderer::Gx2::PerfBytes::Vertex, Size);
    ++Counters().VertexUploads;
    if (Untracked && !HasHash) Content = Utils::HashBytes(Mem + Addr, Size);
    if (B.Valid && B.Reuploads < 255u) ++B.Reuploads;
    B.StableEpochs = 0u;
    if (B.Slab) Vk::FreeBufferSlab(B.Slab, B.LastSerial);

    const bool UseStreamingRing = B.UsesSpan || (B.Reuploads >= 3u && StorageSize <= (4ull << 20));
    VkBuffer OutBuffer = VK_NULL_HANDLE;
    VkDeviceSize OutOffset = 0u;
    if (UseStreamingRing) {
        B.Span = Vk::AllocateUpload(StorageSize, 16u);
        if (!B.Span.Data) {
            B.Valid = false;
            return {};
        }
        B.UsesSpan = true;
        std::memcpy(B.Span.Data, Mem + Addr, Size);
        if (StorageSize > Size) std::memset(static_cast<uint8_t*>(B.Span.Data) + Size, 0, size_t(StorageSize - Size));
        OutBuffer = B.Span.BufferHandle;
        OutOffset = B.Span.Offset;
    } else {
        B.UsesSpan = false;
        B.Span = {};
        B.Slab = Vk::AllocateBufferSlab(Mem + Addr, Size, StorageSize, 16u);
        if (!B.Slab) {
            B.Valid = false;
            return {};
        }
        OutBuffer = B.Slab.Buffer;
        OutOffset = B.Slab.Offset;
    }
    B.Valid = true;
    B.Written = Written;
    B.InvalidateStamp = Stamp;
    B.WriteGen = WriteGen;
    B.Epoch = Epoch;
    if (Untracked) {
        B.Hash = Content;
    }
    B.LastSerial = Vk::GetRecordingSerial();
    return {OutBuffer, OutOffset, Size, UseStreamingRing ? B.Span.ChunkId : 0u, false};
}

void TouchVertexBufferSlice(const uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Epoch, uint64_t Serial) {
    const VertexKey Key{Mem, Addr, Size};
    const size_t MruIdx = (uint64_t(Addr >> 4) ^ (uint64_t(Size) << 5) ^ (uintptr_t(Mem) >> 4)) & 1023u;
    CachedVertexBuffer* Entry = nullptr;
    if (VertexCacheDetail::Mru[MruIdx].Entry && VertexCacheDetail::Mru[MruIdx].Key == Key) {
        Entry = VertexCacheDetail::Mru[MruIdx].Entry;
    } else if (VertexCacheDetail::LastEntry && VertexCacheDetail::LastKey == Key) {
        Entry = VertexCacheDetail::LastEntry;
    } else {
        Entry = VertexCacheDetail::Buffers.Find(Key, FlatVertexBufferTable::HashKey(Key));
    }
    if (Entry && Entry->Valid) {
        Entry->Epoch = Epoch;
        Entry->LastSerial = Serial;
    }
}

void InvalidateVertexCache(uint32_t Addr, uint32_t Size) {
    VertexCacheDetail::Invalidations.Invalidate(Addr, Size);
    ++State().VertexInvalidationGen;
}

void ResetVertexBufferCache() {
    VertexCacheDetail::Buffers.Clear();
    VertexCacheDetail::ResetLookupCaches();
    VertexCacheDetail::PruneEpoch = 0u;
    VertexCacheDetail::Invalidations.Reset();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
