#include "Gx2/RenderApi.hpp"
#include "Gx2/Attrib.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

bool IssueDrawProgram(Program* Prog, uint8_t* Mem, uint32_t Prim, uint32_t Count, uint32_t FirstVertex,
                      const Internal::IndexStream& Indices);

struct IndexSpanKey {
    const uint8_t* Mem{nullptr};
    uint64_t Range{0};
    uint32_t Type{0};
    bool operator==(const IndexSpanKey& Other) const = default;
};

struct IndexSpanKeyHash {
    size_t operator()(const IndexSpanKey& K) const noexcept {
        return size_t(Utils::Avalanche64(K.Range ^ uintptr_t(K.Mem) ^ (uint64_t(K.Type) << 56)));
    }
};

struct CachedIndices {
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    uint64_t Written{0};
    uint64_t Hash{0};
    uint64_t Epoch{0};
    uint64_t InvalidateStamp{0};
    uint64_t ReservedSerial{0};
};

namespace IndexDetail {
struct IdxMruSlot {
    IndexSpanKey Key{};
    CachedIndices* Entry{nullptr};
};

std::unordered_map<IndexSpanKey, CachedIndices, IndexSpanKeyHash> Spans;
std::array<IdxMruSlot, 16> Mru{};
IndexSpanKey LastKey{};
CachedIndices* LastEntry{nullptr};
uint64_t Chunk{0};
Internal::BlockInvalidationTable Invalidations;
} // namespace IndexDetail

void DrawIndexed(uint32_t PrimType, uint32_t Count, uint32_t IndexType, uint32_t IdxGuestAddr, uint32_t FirstVertex,
                 uint8_t* Mem, uint32_t Instances, uint32_t FirstInstance) {
    PerfScope Scope(PerfSlot::Draw);
    auto& S = Internal::State();
    if (!S.ConditionalDraw || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || !Instances || !Count ||
        !IdxGuestAddr)
        return;
    S.DrawInstances = Instances;
    S.DrawFirstInstance = FirstInstance;
    S.InstanceUniform = FirstInstance;
    S.SingleInstanceFetch = (FirstInstance != 0u);
    S.Regs[0x2256u] = PrimType & 31u;

    const bool IsU32 = (IndexType == IndexFormat::Uint32Be || IndexType == IndexFormat::Uint32Le);
    const bool NeedSwap = (IndexType == IndexFormat::Uint16Be || IndexType == IndexFormat::Uint32Be);
    const uint32_t Restart = S.Raster.RestartIndex & (IsU32 ? 0xFFFFFFFFu : 0xFFFFu);
    const uint64_t Bytes64 = uint64_t(Count) * (IsU32 ? 4u : 2u);
    if (Bytes64 > UINT32_MAX || !Internal::MemoryAccessible(Mem, IdxGuestAddr, Bytes64)) return;
    const uint32_t IdxBytes = static_cast<uint32_t>(Bytes64);
    Internal::FlushStreamoutsIfOverlaps(Mem, IdxGuestAddr, IdxBytes);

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
    PerfScope IndexScope(PerfSlot::Index);
    if (Direct) {
        namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
        Stream.Count = Count;
        Stream.Type = IsU32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
        Stream.Restart = RestartOn;
        const IndexSpanKey Key{Mem, (uint64_t(IdxGuestAddr) << 32) | IdxBytes, IndexType};
        const uint64_t Written = WriteGeneration(Mem, IdxGuestAddr, IdxBytes);
        const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
        const uint64_t Serial = Vk::GetRecordingSerial();
        const size_t MruIdx = (Key.Range ^ (Key.Range >> 16) ^ (Key.Range >> 32) ^ (uintptr_t(Mem) >> 4)) & 15u;
        CachedIndices* Cached = nullptr;
        if (IndexDetail::Mru[MruIdx].Entry && IndexDetail::Mru[MruIdx].Key == Key) {
            Cached = IndexDetail::Mru[MruIdx].Entry;
        } else if (IndexDetail::LastEntry && IndexDetail::LastKey == Key) {
            Cached = IndexDetail::LastEntry;
            IndexDetail::Mru[MruIdx] = {Key, Cached};
        } else if (const auto It = IndexDetail::Spans.find(Key); It != IndexDetail::Spans.end()) {
            Cached = &It->second;
            IndexDetail::LastKey = Key;
            IndexDetail::LastEntry = Cached;
            IndexDetail::Mru[MruIdx] = {Key, Cached};
        }
        const bool Untracked = (Written == WriteUntracked);
        const uint64_t Stamp = IndexDetail::Invalidations.QueryStamp(IdxGuestAddr, IdxBytes);
        bool HasHash = false;
        uint64_t Hash = 0;
        bool Hit = false;
        if (Cached && (Cached->ReservedSerial == Serial || Vk::KeepUploadSpanAlive(Cached->Span))) {
            if (!Untracked) {
                Hit = (Written <= Cached->Written && Cached->InvalidateStamp == Stamp);
            } else if (Cached->Epoch == Epoch && Cached->InvalidateStamp == Stamp) {
                Hit = true;
            } else {
                Hash = Utils::HashBytes(Mem + IdxGuestAddr, IdxBytes);
                HasHash = true;
                if (Hash == Cached->Hash) {
                    Cached->Epoch = Epoch;
                    Cached->InvalidateStamp = Stamp;
                    Hit = true;
                }
            }
        }
        if (Hit) {
            Stream.Span = Cached->Span;
            Cached->ReservedSerial = Serial;
        } else {
            Stream.Span = Vk::AllocateUpload(IdxBytes, 16);
            if (!Stream.Span.Data) return;
            RecordPerfBytes(PerfBytes::Index, IdxBytes);
            if (NeedSwap)
                Internal::CopySwappedIndices(Stream.Span.Data, Mem + IdxGuestAddr, Count, IsU32);
            else
                std::memcpy(Stream.Span.Data, Mem + IdxGuestAddr, IdxBytes);
            if (Stream.Span.ChunkId) {
                if (IndexDetail::Chunk != Stream.Span.ChunkId) {
                    std::erase_if(IndexDetail::Spans,
                                  [](const auto& Item) { return !Vk::IsUploadSpanResident(Item.second.Span); });
                    IndexDetail::Chunk = Stream.Span.ChunkId;
                    IndexDetail::Mru.fill({});
                    IndexDetail::LastKey = {};
                    IndexDetail::LastEntry = nullptr;
                    Cached = nullptr;
                }
                if (!Cached) Cached = &IndexDetail::Spans[Key];
                if (Untracked && !HasHash) Hash = Utils::HashBytes(Mem + IdxGuestAddr, IdxBytes);
                *Cached = {Stream.Span, Written, Hash, Epoch, Stamp, Serial};
                IndexDetail::LastKey = Key;
                IndexDetail::LastEntry = Cached;
                IndexDetail::Mru[MruIdx] = {Key, Cached};
            }
        }
        IndexScope.Stop();
        IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Count, FirstVertex, Stream);
        return;
    }

    std::vector<uint32_t> Expanded;
    if (!Internal::ExpandPrimitiveIndices(Mem + IdxGuestAddr, Count, IsU32, NeedSwap, Mode, Topology, RestartOn,
                                          Restart, Expanded, Stream.Restart)) {
        return;
    }
    Stream.Count = uint32_t(Expanded.size());
    Stream.Type = VK_INDEX_TYPE_UINT32;
    Stream.Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Expanded.size() * 4u, 16);
    if (!Stream.Span.Data) return;
    RecordPerfBytes(PerfBytes::Index, Expanded.size() * 4u);
    std::memcpy(Stream.Span.Data, Expanded.data(), Expanded.size() * 4u);
    IndexScope.Stop();
    IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Stream.Count, FirstVertex, Stream);
}

void ResetIndexedCache() {
    IndexDetail::Spans.clear();
    IndexDetail::Mru.fill({});
    IndexDetail::LastKey = {};
    IndexDetail::LastEntry = nullptr;
    IndexDetail::Chunk = 0;
    IndexDetail::Invalidations.Reset();
}

namespace Internal {
void InvalidateIndexCache(uint32_t Addr, uint32_t Size) {
    IndexDetail::Invalidations.Invalidate(Addr, Size);
}
} // namespace Internal

} // namespace SplatPortEngine::Renderer::Backends::Gx2
