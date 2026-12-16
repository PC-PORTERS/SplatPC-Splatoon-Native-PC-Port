#include "Gx2/RenderApi.hpp"
#include "Gx2/Attrib.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/FlatIndexSpanTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

bool IssueDrawProgram(Program* Prog, uint8_t* Mem, uint32_t Prim, uint32_t Count, uint32_t FirstVertex,
                      const Internal::IndexStream& Indices);

namespace IndexDetail {
using IndexSpanKey = Internal::IndexSpanKey;
using CachedIndices = Internal::CachedIndices;

struct IdxMruSlot {
    IndexSpanKey Key{};
    CachedIndices* Entry{nullptr};
};

struct alignas(64) IdxMruSet {
    IdxMruSlot Ways[2]{};
};

Internal::FlatIndexSpanTable Spans;
std::array<IdxMruSet, 256> Mru{};
IndexSpanKey LastKey{};
CachedIndices* LastEntry{nullptr};
uint64_t Chunk{0};
Internal::BlockInvalidationTable Invalidations;

inline void ResetLookupCaches() {
    Mru.fill({});
    LastKey = {};
    LastEntry = nullptr;
}
} // namespace IndexDetail

void DrawIndexed(uint32_t PrimType, uint32_t Count, uint32_t IndexType, uint32_t IdxGuestAddr, uint32_t FirstVertex,
                 uint8_t* Mem, uint32_t Instances, uint32_t FirstInstance) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Draw);
    auto& S = Internal::State();
    if (!S.ConditionalDraw || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || !Instances || !Count ||
        !IdxGuestAddr)
        return;
    S.DrawInstances = Instances;
    S.DrawFirstInstance = FirstInstance;
    S.InstanceUniform = FirstInstance;
    S.SingleInstanceFetch = (FirstInstance != 0u);
    S.Regs[0x2256u] = PrimType & 31u;

    const bool IsU32 =
        (IndexType == Renderer::Gx2::IndexFormat::Uint32Be || IndexType == Renderer::Gx2::IndexFormat::Uint32Le);
    const bool NeedSwap =
        (IndexType == Renderer::Gx2::IndexFormat::Uint16Be || IndexType == Renderer::Gx2::IndexFormat::Uint32Be);
    const uint32_t Restart = S.Raster.RestartIndex & (IsU32 ? 0xFFFFFFFFu : 0xFFFFu);
    const uint64_t Bytes64 = uint64_t(Count) * (IsU32 ? 4u : 2u);
    if (Bytes64 > UINT32_MAX || !Internal::MemoryAccessible(Mem, IdxGuestAddr, Bytes64)) return;
    const uint32_t IdxBytes = static_cast<uint32_t>(Bytes64);

    const unsigned Mode = PrimType & 31u;
    const bool RestartOn = S.Raster.PrimitiveRestart;
    const VkPrimitiveTopology Topology = Internal::PrimitiveToVk(PrimType);
    const bool Direct =
        Mode != 0x13u && Mode != 0x14u && Mode != 0x0Du &&
        (!RestartOn ||
         (Restart == (IsU32 ? UINT32_MAX : 0xFFFFu) &&
          (!Internal::IsListTopology(Topology) || ::SplatPortEngine::Renderer::Vulkan::GetCaps().ListRestart)));

    Internal::IndexStream Stream{};
    Stream.Indexed = true;
    Renderer::Gx2::PerfScope IndexScope(Renderer::Gx2::PerfSlot::Index);
    if (Direct) {
        namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
        Stream.Count = Count;
        Stream.Type = IsU32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
        Stream.Restart = RestartOn;
        VkBuffer GpuIdxBuf = VK_NULL_HANDLE;
        VkDeviceSize GpuIdxOff = 0u;
        if (!NeedSwap && Internal::TryResolveGpuStreamoutBuffer(Mem, IdxGuestAddr, IdxBytes, GpuIdxBuf, GpuIdxOff)) {
            Stream.Span.BufferHandle = GpuIdxBuf;
            Stream.Span.Offset = GpuIdxOff;
            Stream.Span.Size = IdxBytes;
            IndexScope.Stop();
            IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Count, FirstVertex, Stream);
            return;
        }
        if (Internal::HasPendingStreamouts()) Internal::FlushStreamoutsIfOverlaps(Mem, IdxGuestAddr, IdxBytes);
        const IndexDetail::IndexSpanKey Key{Mem, (uint64_t(IdxGuestAddr) << 32) | IdxBytes, IndexType};
        const uint64_t KeyHash = Internal::FlatIndexSpanTable::HashKey(Key);
        const uint64_t Written = Renderer::Gx2::WriteGeneration(Mem, IdxGuestAddr, IdxBytes);
        const uint64_t Epoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
        const uint64_t Serial = Vk::GetRecordingSerial();
        auto& Set = IndexDetail::Mru[(KeyHash >> 7) & 255u];
        IndexDetail::CachedIndices* Cached = nullptr;
        if (IndexDetail::LastEntry && IndexDetail::LastKey == Key) {
            Cached = IndexDetail::LastEntry;
        } else if (Set.Ways[0].Entry && Set.Ways[0].Key == Key) {
            Cached = Set.Ways[0].Entry;
        } else if (Set.Ways[1].Entry && Set.Ways[1].Key == Key) {
            Cached = Set.Ways[1].Entry;
        } else if (auto* Found = IndexDetail::Spans.Find(Key, KeyHash)) {
            Cached = Found;
            IndexDetail::LastKey = Key;
            IndexDetail::LastEntry = Cached;
            Set.Ways[1] = Set.Ways[0];
            Set.Ways[0] = {Key, Cached};
        }
        const bool Untracked = (Written == Renderer::Gx2::WriteUntracked);
        const bool TrackWrites = Untracked && Renderer::Gx2::GuestWriteTrackingEnabled();
        uint64_t Stamp = 0u, WriteGen = 0u;
        bool HasStamp = false, HasWriteGen = false;
        auto GetWriteGen = [&]() -> uint64_t {
            if (!HasWriteGen && (HasWriteGen = true))
                WriteGen = TrackWrites ? Renderer::Gx2::GuestWriteGeneration(IdxGuestAddr, IdxBytes) : 0u;
            return WriteGen;
        };
        const bool StaticReady = TrackWrites && Cached && Cached->Slab && Cached->StableEpochs >= 2u;
        bool HasHash = false, Hit = false;
        uint64_t Hash = 0;
        if (Cached && (Cached->Slab || Cached->ReservedSerial == Serial || Vk::IsUploadSpanResident(Cached->Span))) {
            Stamp = IndexDetail::Invalidations.QueryStamp(IdxGuestAddr, IdxBytes);
            HasStamp = true;
            if (!Untracked) {
                Hit = (Written <= Cached->Written && Cached->InvalidateStamp == Stamp);
            } else if (Cached->Epoch == Epoch && Cached->InvalidateStamp == Stamp &&
                       (!StaticReady || Cached->WriteGen == GetWriteGen())) {
                Hit = true;
            } else if (StaticReady && Cached->InvalidateStamp == Stamp && Cached->WriteGen == GetWriteGen()) {
                Cached->Epoch = Epoch;
                Hit = true;
            } else if ((Hash = Utils::HashBytes(Mem + IdxGuestAddr, IdxBytes), HasHash = true, Hash == Cached->Hash)) {
                if (Cached->Epoch != Epoch && Cached->StableEpochs < 255u) ++Cached->StableEpochs;
                Cached->Epoch = Epoch;
                Cached->InvalidateStamp = Stamp;
                if (TrackWrites) Cached->WriteGen = GetWriteGen();
                Hit = true;
            }
        }
        if (Hit) {
            Cached->Epoch = Epoch;
            if (Cached->Slab) {
                Stream.Span = {Cached->Slab.Buffer, Cached->Slab.Offset, IdxBytes, nullptr, UINT64_MAX};
                Cached->ReservedSerial = Serial;
            } else {
                const bool RingAlive = Cached->ReservedSerial == Serial || Vk::KeepUploadSpanAlive(Cached->Span);
                if (!RingAlive || Cached->StableHits >= 2u) {
                    const uint8_t* SrcBytes = Mem + IdxGuestAddr;
                    std::vector<uint8_t> Swapped;
                    if (NeedSwap) {
                        Swapped.resize(IdxBytes);
                        Internal::CopySwappedIndices(Swapped.data(), SrcBytes, Count, IsU32);
                        SrcBytes = Swapped.data();
                    }
                    Cached->Slab = Vk::AllocateBufferSlab(SrcBytes, IdxBytes, IdxBytes, 16u);
                }
                if (Cached->Slab) {
                    Stream.Span = {Cached->Slab.Buffer, Cached->Slab.Offset, IdxBytes, nullptr, UINT64_MAX};
                    Cached->Span = Stream.Span;
                    Cached->ReservedSerial = Serial;
                } else if (RingAlive) {
                    ++Cached->StableHits;
                    Stream.Span = Cached->Span;
                    Cached->ReservedSerial = Serial;
                } else {
                    Hit = false;
                }
            }
        }
        if (!Hit) {
            if (Cached && Cached->Slab) Vk::FreeBufferSlab(Cached->Slab, Cached->ReservedSerial);
            Stream.Span = Vk::AllocateUpload(IdxBytes, 16);
            if (!Stream.Span.Data) return;
            Renderer::Gx2::RecordPerfBytes(Renderer::Gx2::PerfBytes::Index, IdxBytes);
            if (NeedSwap)
                Internal::CopySwappedIndices(Stream.Span.Data, Mem + IdxGuestAddr, Count, IsU32);
            else
                std::memcpy(Stream.Span.Data, Mem + IdxGuestAddr, IdxBytes);
            if (Stream.Span.ChunkId) {
                if (IndexDetail::Chunk != Stream.Span.ChunkId) {
                    IndexDetail::Spans.Prune(Epoch);
                    IndexDetail::ResetLookupCaches();
                    IndexDetail::Chunk = Stream.Span.ChunkId;
                    Cached = nullptr;
                }
                if (!Cached) {
                    bool Rehashed = false;
                    Cached = IndexDetail::Spans.FindOrInsert(Key, KeyHash, Rehashed);
                    if (Rehashed) IndexDetail::ResetLookupCaches();
                }
                if (Untracked && !HasHash) Hash = Utils::HashBytes(Mem + IdxGuestAddr, IdxBytes);
                if (!HasStamp) Stamp = IndexDetail::Invalidations.QueryStamp(IdxGuestAddr, IdxBytes);
                *Cached = {Stream.Span, {}, Written, Hash, Epoch, Stamp, 0u, Serial, 0u, 0u};
                IndexDetail::LastKey = Key;
                IndexDetail::LastEntry = Cached;
                Set.Ways[1] = Set.Ways[0];
                Set.Ways[0] = {Key, Cached};
            }
        }
        IndexScope.Stop();
        IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Count, FirstVertex, Stream);
        return;
    }

    if (Internal::HasPendingStreamouts()) Internal::FlushStreamoutsIfOverlaps(Mem, IdxGuestAddr, IdxBytes);
    std::vector<uint32_t> Expanded;
    if (!Internal::ExpandPrimitiveIndices(Mem + IdxGuestAddr, Count, IsU32, NeedSwap, Mode, Topology, RestartOn,
                                          Restart, Expanded, Stream.Restart)) {
        return;
    }
    Stream.Count = uint32_t(Expanded.size());
    Stream.Type = VK_INDEX_TYPE_UINT32;
    Stream.Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Expanded.size() * 4u, 16);
    if (!Stream.Span.Data) return;
    Renderer::Gx2::RecordPerfBytes(Renderer::Gx2::PerfBytes::Index, Expanded.size() * 4u);
    std::memcpy(Stream.Span.Data, Expanded.data(), Expanded.size() * 4u);
    IndexScope.Stop();
    IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Stream.Count, FirstVertex, Stream);
}

void ResetIndexedCache() {
    IndexDetail::Spans.Clear();
    IndexDetail::ResetLookupCaches();
    IndexDetail::Chunk = 0;
    IndexDetail::Invalidations.Reset();
}

namespace Internal {
void InvalidateIndexCache(uint32_t Addr, uint32_t Size) {
    IndexDetail::Invalidations.Invalidate(Addr, Size);
}
} // namespace Internal

} // namespace SplatPortEngine::Renderer::Backends::Gx2
