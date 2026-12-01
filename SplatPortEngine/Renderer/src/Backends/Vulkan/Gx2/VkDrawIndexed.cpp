#include "Gx2/RenderApi.hpp"
#include "Gx2/Attrib.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <cstring>
#include <immintrin.h>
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
};

namespace IndexDetail {
std::unordered_map<IndexSpanKey, CachedIndices, IndexSpanKeyHash> Spans;
uint64_t Chunk{0};

static uint32_t ReadGuestIndex(const uint8_t* Ptr, bool IsU32, bool NeedSwap) {
    if (IsU32) {
        return NeedSwap
                   ? (uint32_t(Ptr[0]) << 24) | (uint32_t(Ptr[1]) << 16) | (uint32_t(Ptr[2]) << 8) | Ptr[3]
                   : uint32_t(Ptr[0]) | (uint32_t(Ptr[1]) << 8) | (uint32_t(Ptr[2]) << 16) | (uint32_t(Ptr[3]) << 24);
    }
    return NeedSwap ? (uint32_t(Ptr[0]) << 8) | Ptr[1] : uint32_t(Ptr[0]) | (uint32_t(Ptr[1]) << 8);
}

static bool ExpandIndices(const uint8_t* Src, uint32_t Count, bool IsU32, bool NeedSwap, unsigned Mode,
                          VkPrimitiveTopology Topology, bool RestartOn, uint32_t Restart, std::vector<uint32_t>& Out,
                          bool& OutVkRestart) {
    Out.clear();
    Out.reserve(Count + 8u);
    const size_t Step = IsU32 ? 4u : 2u;
    if (Mode == 0x13u || Mode == 0x14u) {
        const bool Strip = (Mode == 0x14u);
        std::vector<uint32_t> Segment;
        auto Emit = [&] {
            for (size_t I = 0u; I + 3u < Segment.size(); I += (Strip ? 2u : 4u)) {
                const uint32_t A = Segment[I], B = Segment[I + 1u], C = Segment[I + 2u], D = Segment[I + 3u];
                if (Strip)
                    Out.insert(Out.end(), {A, B, D, C});
                else
                    Out.insert(Out.end(), {A, B, C, D});
            }
            Segment.clear();
        };
        for (uint32_t I = 0u; I < Count; ++I) {
            const uint32_t V = ReadGuestIndex(Src + I * Step, IsU32, NeedSwap);
            if (RestartOn && V == Restart)
                Emit();
            else
                Segment.push_back(V);
        }
        Emit();
        OutVkRestart = false;
    } else {
        const bool VkRestart = RestartOn && (!Internal::IsListTopology(Topology) ||
                                             ::SplatPortEngine::Renderer::Vulkan::GetCaps().ListRestart);
        uint32_t First = UINT32_MAX;
        bool SegmentOpen = false;
        for (uint32_t I = 0u; I < Count; ++I) {
            const uint32_t V = ReadGuestIndex(Src + I * Step, IsU32, NeedSwap);
            if (RestartOn && V == Restart) {
                if (Mode == 0x0Du && SegmentOpen && First != UINT32_MAX) Out.push_back(First);
                SegmentOpen = false;
                First = UINT32_MAX;
                if (VkRestart) Out.push_back(0xFFFFFFFFu);
                continue;
            }
            if (!SegmentOpen) {
                First = V;
                SegmentOpen = true;
            }
            Out.push_back(V);
        }
        if (Mode == 0x0Du && SegmentOpen && First != UINT32_MAX) Out.push_back(First);
        OutVkRestart = VkRestart;
    }
    return !Out.empty();
}
} // namespace IndexDetail

#if defined(__GNUC__) || defined(__clang__)
__attribute__((target("ssse3")))
#endif
static void
CopySwappedIndices(uint8_t* Dst, const uint8_t* Src, uint32_t Count, bool IsU32) {
    const size_t Bytes = size_t(Count) * (IsU32 ? 4u : 2u);
    size_t I = 0;
#if defined(__x86_64__)
    if (__builtin_cpu_supports("ssse3") != 0) {
        const __m128i Order = IsU32 ? _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12)
                                    : _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
        for (; I + 16u <= Bytes; I += 16u) {
            _mm_storeu_si128(reinterpret_cast<__m128i*>(Dst + I),
                             _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(Src + I)), Order));
        }
    }
#endif
    for (; I < Bytes; I += (IsU32 ? 4u : 2u)) {
        if (IsU32) {
            Dst[I] = Src[I + 3];
            Dst[I + 1] = Src[I + 2];
            Dst[I + 2] = Src[I + 1];
            Dst[I + 3] = Src[I];
        } else {
            Dst[I] = Src[I + 1];
            Dst[I + 1] = Src[I];
        }
    }
}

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
    if (Direct) {
        Stream.Count = Count;
        Stream.Type = IsU32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
        Stream.Restart = RestartOn;
        const IndexSpanKey Key{Mem, (uint64_t(IdxGuestAddr) << 32) | IdxBytes, IndexType};
        const uint64_t Written = WriteGeneration(Mem, IdxGuestAddr, IdxBytes);
        const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
        auto It = IndexDetail::Spans.find(Key);
        const bool Untracked = (Written == WriteUntracked);
        uint64_t Hash = 0;
        const bool Hit = It != IndexDetail::Spans.end() &&
                         ::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(It->second.Span) &&
                         (Untracked ? ((Hash = Internal::HashBytes(Mem + IdxGuestAddr, IdxBytes)) == It->second.Hash)
                                    : (Written <= It->second.Written));
        if (Hit) {
            Stream.Span = It->second.Span;
            It->second.Epoch = Epoch;
        } else {
            Stream.Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(IdxBytes, 16);
            if (!Stream.Span.Data) return;
            RecordPerfBytes(PerfBytes::Index, IdxBytes);
            if (NeedSwap)
                CopySwappedIndices(Stream.Span.Data, Mem + IdxGuestAddr, Count, IsU32);
            else
                std::memcpy(Stream.Span.Data, Mem + IdxGuestAddr, IdxBytes);
            if (Stream.Span.ChunkId) {
                if (IndexDetail::Chunk != Stream.Span.ChunkId) {
                    std::erase_if(IndexDetail::Spans, [](const auto& Item) {
                        return !::SplatPortEngine::Renderer::Vulkan::IsUploadSpanResident(Item.second.Span);
                    });
                    IndexDetail::Chunk = Stream.Span.ChunkId;
                }
                if (Untracked && !Hash) Hash = Internal::HashBytes(Mem + IdxGuestAddr, IdxBytes);
                IndexDetail::Spans[Key] = {Stream.Span, Written, Hash, Epoch};
            }
        }
        IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Count, FirstVertex, Stream);
        return;
    }

    std::vector<uint32_t> Expanded;
    if (!IndexDetail::ExpandIndices(Mem + IdxGuestAddr, Count, IsU32, NeedSwap, Mode, Topology, RestartOn, Restart,
                                    Expanded, Stream.Restart)) {
        return;
    }
    Stream.Count = uint32_t(Expanded.size());
    Stream.Type = VK_INDEX_TYPE_UINT32;
    Stream.Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Expanded.size() * 4u, 16);
    if (!Stream.Span.Data) return;
    RecordPerfBytes(PerfBytes::Index, Expanded.size() * 4u);
    std::memcpy(Stream.Span.Data, Expanded.data(), Expanded.size() * 4u);
    IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Stream.Count, FirstVertex, Stream);
}

void ResetIndexedCache() {
    IndexDetail::Spans.clear();
    IndexDetail::Chunk = 0;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
