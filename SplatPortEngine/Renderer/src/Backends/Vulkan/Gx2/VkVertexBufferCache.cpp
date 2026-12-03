#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct VertexKey {
    const uint8_t* Mem{nullptr};
    uint32_t Addr{0};
    uint32_t Size{0};
    bool operator==(const VertexKey& Other) const = default;
};

struct VertexKeyHash {
    size_t operator()(const VertexKey& K) const noexcept {
        return size_t(Utils::Avalanche64((uint64_t(K.Addr) << 32) ^ K.Size ^ uintptr_t(K.Mem)));
    }
};

struct CachedVertexBuffer {
    ::SplatPortEngine::Renderer::Vulkan::Buffer Buf{};
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    uint64_t Written{0};
    uint64_t Hash{0};
    uint64_t Epoch{0};
    uint64_t InvalidateStamp{0};
    uint64_t LastUse{0};
    uint64_t LastSerial{0};
    bool Valid{false};
    bool UsesSpan{false};
};

namespace VertexCacheDetail {
namespace Vk = ::SplatPortEngine::Renderer::Vulkan;

struct VboMruSlot {
    VertexKey Key{};
    CachedVertexBuffer* Entry{nullptr};
};

std::unordered_map<VertexKey, CachedVertexBuffer, VertexKeyHash> Buffers;
std::array<VboMruSlot, 64> Mru{};
VertexKey LastKey{};
CachedVertexBuffer* LastEntry{nullptr};
uint64_t VertexClock{0};
BlockInvalidationTable Invalidations;
} // namespace VertexCacheDetail

VboSlice CachedVertexBufferSlice(uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Written, uint32_t Stride) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    const uint64_t Padding =
        std::max<uint64_t>(16u, std::min<uint64_t>(Stride, Vk::GetCaps().Limits.maxVertexInputBindingStride));
    const uint64_t StorageSize = uint64_t(Size) + Padding;
    const VertexKey Key{Mem, Addr, Size};
    const size_t MruIdx = (uint64_t(Addr) ^ (uint64_t(Size) << 7) ^ (uintptr_t(Mem) >> 4)) & 63u;
    CachedVertexBuffer* Entry = nullptr;
    if (VertexCacheDetail::Mru[MruIdx].Entry && VertexCacheDetail::Mru[MruIdx].Key == Key) {
        Entry = VertexCacheDetail::Mru[MruIdx].Entry;
    } else if (VertexCacheDetail::LastEntry && VertexCacheDetail::LastKey == Key) {
        Entry = VertexCacheDetail::LastEntry;
        VertexCacheDetail::Mru[MruIdx] = {Key, Entry};
    } else {
        Entry = &VertexCacheDetail::Buffers[Key];
        VertexCacheDetail::LastKey = Key;
        VertexCacheDetail::LastEntry = Entry;
        VertexCacheDetail::Mru[MruIdx] = {Key, Entry};
    }
    auto& B = *Entry;
    B.LastUse = ++VertexCacheDetail::VertexClock;

    const bool Untracked = (Written == WriteUntracked);
    const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
    const uint64_t Stamp = VertexCacheDetail::Invalidations.QueryStamp(Addr, Size);
    bool Hit = false;
    bool HasHash = false;
    uint64_t Content = 0;
    if (B.Valid && ((B.UsesSpan && B.Span.Size >= StorageSize) || (!B.UsesSpan && B.Buf.Size >= StorageSize))) {
        if (Untracked) {
            if (B.Epoch == Epoch && B.InvalidateStamp == Stamp) {
                Hit = true;
            } else {
                Content = Utils::HashBytes(Mem + Addr, Size);
                HasHash = true;
                if (Content == B.Hash) {
                    B.Epoch = Epoch;
                    B.InvalidateStamp = Stamp;
                    Hit = true;
                }
            }
        } else {
            Hit = Written <= B.Written && B.InvalidateStamp == Stamp;
        }
    }
    if (Hit && B.UsesSpan && !Vk::KeepUploadSpanAlive(B.Span)) Hit = false;
    if (Hit) {
        B.LastSerial = Vk::GetRecordingSerial();
        return {B.UsesSpan ? B.Span.BufferHandle : B.Buf.Handle, B.UsesSpan ? B.Span.Offset : 0u, Size};
    }

    RecordPerfBytes(PerfBytes::Vertex, Size);
    ++Counters().VertexUploads;
    if (Untracked && !HasHash) Content = Utils::HashBytes(Mem + Addr, Size);
    const bool UseRing =
        StorageSize <= (4ull << 20) && (B.UsesSpan || (B.Buf.Handle && B.LastSerial > Vk::GetKnownCompletedSerial()));
    VkBuffer OutBuffer = VK_NULL_HANDLE;
    VkDeviceSize OutOffset = 0u;
    if (UseRing) {
        if (B.Buf.Handle) Vk::DestroyBuffer(B.Buf);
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
        if (!B.Buf.Handle || B.Buf.Size < StorageSize || B.LastSerial > Vk::GetKnownCompletedSerial()) {
            Vk::DestroyBuffer(B.Buf);
            B.Buf = Vk::CreateBuffer(StorageSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Vk::MemoryUse::Upload);
        }
        if (!B.Buf.Handle || !B.Buf.Memory.Mapped) {
            B.Valid = false;
            return {};
        }
        std::memcpy(B.Buf.Memory.Mapped, Mem + Addr, Size);
        if (B.Buf.Size > Size)
            std::memset(static_cast<uint8_t*>(B.Buf.Memory.Mapped) + Size, 0, size_t(B.Buf.Size - Size));
        if (!Vk::FlushMappedMemory(B.Buf.Memory, 0, B.Buf.Size)) {
            B.Valid = false;
            return {};
        }
        OutBuffer = B.Buf.Handle;
    }
    B.Valid = true;
    B.Written = Written;
    B.InvalidateStamp = Stamp;
    if (Untracked) {
        B.Hash = Content;
        B.Epoch = Epoch;
    }
    B.LastSerial = Vk::GetRecordingSerial();
    return {OutBuffer, OutOffset, Size};
}

void InvalidateVertexCache(uint32_t Addr, uint32_t Size) {
    VertexCacheDetail::Invalidations.Invalidate(Addr, Size);
}

void ResetVertexBufferCache() {
    for (auto& [Key, B] : VertexCacheDetail::Buffers) VertexCacheDetail::Vk::DestroyBuffer(B.Buf);
    VertexCacheDetail::Buffers.clear();
    VertexCacheDetail::Mru.fill({});
    VertexCacheDetail::LastKey = {};
    VertexCacheDetail::LastEntry = nullptr;
    VertexCacheDetail::Invalidations.Reset();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
