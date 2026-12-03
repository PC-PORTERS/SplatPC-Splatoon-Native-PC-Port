#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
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
    uint64_t Written{0};
    uint64_t Hash{0};
    uint64_t ReservedSerial{0};
    uint64_t VerifiedBatch{0};
    uint64_t Epoch{0};
    uint64_t InvalidateStamp{0};
    bool Valid{false};
};

namespace UboCacheDetail {
struct UboMruSlot {
    UniformSpanKey Key{};
    CachedUboSpan* Entry{nullptr};
};

std::unordered_map<UniformSpanKey, CachedUboSpan, UniformSpanKeyHash> Spans;
std::array<UboMruSlot, 64> Mru{};
UniformSpanKey LastKey{};
CachedUboSpan* LastEntry{nullptr};
uint64_t Chunk{0};
BlockInvalidationTable Invalidations;
} // namespace UboCacheDetail

::SplatPortEngine::Renderer::Vulkan::UploadSpan UploadProgramUfBlock(Program& Prog, unsigned Stage, std::string& Block,
                                                                     VkDeviceSize BlockSize, VkDeviceSize Align) {
    const uint64_t Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    auto& Slots = Prog.UfBlockSlots[Stage];
    int HitSlot = -1;
    const uint8_t MruIdx = Prog.UfBlockMru[Stage];
    if (Slots[MruIdx].Bytes == Block) {
        HitSlot = int(MruIdx);
    } else {
        for (unsigned I = 0; I < Slots.size(); ++I) {
            if (I != MruIdx && Slots[I].Bytes == Block) {
                HitSlot = int(I);
                Prog.UfBlockMru[Stage] = uint8_t(I);
                break;
            }
        }
    }
    if (HitSlot >= 0) {
        auto& Slot = Slots[size_t(HitSlot)];
        if (Slot.ReservedSerial != Serial) {
            if (!::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(Slot.Span)) {
                Slot.Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(BlockSize, Align);
                if (!Slot.Span.Data) return {};
                std::memcpy(Slot.Span.Data, Slot.Bytes.data(), BlockSize);
            }
            Slot.ReservedSerial = Serial;
        }
        return Slot.Span;
    }

    ++Counters().UniformUploads;
    const uint8_t DstIdx = Prog.UfBlockNext[Stage];
    Prog.UfBlockNext[Stage] = uint8_t((DstIdx + 1u) & 3u);
    Prog.UfBlockMru[Stage] = DstIdx;
    auto& Slot = Slots[DstIdx];
    Slot.Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(BlockSize, Align);
    if (!Slot.Span.Data) return {};
    std::memcpy(Slot.Span.Data, Block.data(), BlockSize);
    Slot.Bytes.swap(Block);
    Slot.ReservedSerial = Serial;
    return Slot.Span;
}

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
        (uint64_t(Addr) ^ (uint64_t(Size) << 7) ^ (uint64_t(Bytes) << 17) ^ (uintptr_t(Mem) >> 4)) & 63u;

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
    if (Cached && Cached->Valid) {
        if (!Untracked) {
            Unchanged = (Written <= Cached->Written && Cached->InvalidateStamp == Stamp);
        } else if (BatchId != 0u && Cached->VerifiedBatch == BatchId && Cached->InvalidateStamp == Stamp) {
            Unchanged = true;
            HasHash = true;
            Hash = Cached->Hash;
        } else {
            Hash = Utils::HashBytes(Mem + Addr, Size);
            HasHash = true;
            if (Hash == Cached->Hash) {
                Unchanged = true;
                Cached->VerifiedBatch = BatchId;
                Cached->InvalidateStamp = Stamp;
            }
        }
        if (Unchanged && (Cached->ReservedSerial == Serial || Vk::KeepUploadSpanAlive(Cached->Span))) {
            Cached->ReservedSerial = Serial;
            Cached->Epoch = Epoch;
            return Cached->Span;
        }
    }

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
            std::erase_if(UboCacheDetail::Spans,
                          [](const auto& Item) { return !Vk::IsUploadSpanResident(Item.second.Span); });
            UboCacheDetail::Chunk = Span.ChunkId;
            UboCacheDetail::Mru.fill({});
            UboCacheDetail::LastKey = {};
            UboCacheDetail::LastEntry = nullptr;
            Cached = nullptr;
        }
        if (!Cached) Cached = &UboCacheDetail::Spans[Key];
        if (Untracked && !HasHash) Hash = Utils::HashBytes(Mem + Addr, Size);
        Cached->Span = Span;
        Cached->Written = Written;
        Cached->Hash = Hash;
        Cached->ReservedSerial = Serial;
        Cached->VerifiedBatch = BatchId;
        Cached->Epoch = Epoch;
        Cached->InvalidateStamp = Stamp;
        Cached->Valid = true;
        UboCacheDetail::LastKey = Key;
        UboCacheDetail::LastEntry = Cached;
        UboCacheDetail::Mru[MruIdx] = {Key, Cached};
    }
    return Span;
}

void InvalidateUniformCache(uint32_t Addr, uint32_t Size) {
    UboCacheDetail::Invalidations.Invalidate(Addr, Size);
}

void ResetUniformSpanCache() {
    UboCacheDetail::Spans.clear();
    UboCacheDetail::Mru.fill({});
    UboCacheDetail::LastKey = {};
    UboCacheDetail::LastEntry = nullptr;
    UboCacheDetail::Chunk = 0;
    UboCacheDetail::Invalidations.Reset();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
