#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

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
    uint64_t Epoch{0};
    bool Valid{false};
};

namespace UboCacheDetail {
std::unordered_map<UniformSpanKey, CachedUboSpan, UniformSpanKeyHash> Spans;
uint64_t Chunk{0};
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
        if (Slot.ReservedSerial != Serial || !::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(Slot.Span)) {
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
    if (OverrideSrc) {
        const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
            ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Bytes, Align);
        if (!Span.Data) return {};
        std::memcpy(Span.Data, OverrideSrc, Size);
        if (Bytes > Size) std::memset(Span.Data + Size, 0, Bytes - Size);
        ++Counters().UniformBufferUploads;
        return Span;
    }

    const UniformSpanKey Key{Mem, Addr, Size, Bytes};
    const uint64_t Written = WriteGeneration(Mem, Addr, Size);
    const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
    auto& Cached = UboCacheDetail::Spans[Key];
    const bool Untracked = (Written == WriteUntracked);
    uint64_t Hash = 0;
    const bool Resident = Cached.Valid && ::SplatPortEngine::Renderer::Vulkan::IsUploadSpanResident(Cached.Span);
    if (Resident &&
        (Untracked ? ((Hash = Utils::HashBytes(Mem + Addr, Size)) == Cached.Hash) : (Written <= Cached.Written))) {
        ::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(Cached.Span);
        Cached.Epoch = Epoch;
        return Cached.Span;
    }

    const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
        ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Bytes, Align);
    if (!Span.Data) return {};
    RecordPerfBytes(PerfBytes::UniformBlock, Size);
    ++Counters().UniformBufferUploads;
    std::memcpy(Span.Data, Mem + Addr, Size);
    if (Bytes > Size) std::memset(Span.Data + Size, 0, Bytes - Size);
    if (Span.ChunkId) {
        if (UboCacheDetail::Chunk != Span.ChunkId) {
            std::erase_if(UboCacheDetail::Spans, [](const auto& Item) {
                return !::SplatPortEngine::Renderer::Vulkan::IsUploadSpanResident(Item.second.Span);
            });
            UboCacheDetail::Chunk = Span.ChunkId;
        }
        auto& Updated = UboCacheDetail::Spans[Key];
        Updated.Span = Span;
        Updated.Written = Written;
        Updated.Hash = (Untracked && !Hash) ? Utils::HashBytes(Mem + Addr, Size) : Hash;
        Updated.Epoch = Epoch;
        Updated.Valid = true;
    }
    return Span;
}

void ResetUniformSpanCache() {
    UboCacheDetail::Spans.clear();
    UboCacheDetail::Chunk = 0;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
