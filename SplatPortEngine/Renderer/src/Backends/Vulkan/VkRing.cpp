#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

inline constexpr VkDeviceSize RingChunkSize = 16ull << 20;

struct UploadChunk {
    Buffer Buf{};
    VkDeviceSize Used{0};
    uint64_t LastSerial{0};
    uint64_t Id{0};
};

struct RingState {
    std::vector<UploadChunk> Chunks;
    int ActiveChunk{-1};
    uint64_t NextChunkId{0};
    std::vector<VkMappedMemoryRange> UploadFlushes;
};

RingState& GetRingState() {
    static RingState State;
    return State;
}

static VkDeviceSize AlignUp(VkDeviceSize Value, VkDeviceSize Align) {
    return (Value + Align - 1u) / Align * Align;
}

static VkMappedMemoryRange MakeMappedRange(const Allocation& Alloc, VkDeviceSize Atom, VkDeviceSize Offset,
                                           VkDeviceSize Bytes) {
    VkMappedMemoryRange Range{};
    Range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    Range.memory = Alloc.Memory;
    const VkDeviceSize Begin = Alloc.Offset + Offset;
    Range.offset = (Begin / Atom) * Atom;
    const VkDeviceSize Available = Alloc.Size - Offset;
    const VkDeviceSize End = Begin + std::min(Bytes, Available);
    Range.size = std::min(AlignUp(End, Atom), Alloc.BackingSize) - Range.offset;
    return Range;
}

void QueueUploadFlush(const Allocation& Alloc, VkDeviceSize Offset, VkDeviceSize Bytes) {
    if ((Alloc.Properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0u) return;
    auto Range = MakeMappedRange(Alloc, GetCaps().Limits.nonCoherentAtomSize, Offset, Bytes);
    auto& Flushes = GetRingState().UploadFlushes;
    if (!Flushes.empty()) {
        auto& Last = Flushes.back();
        if (Last.memory == Range.memory && Last.offset + Last.size == Range.offset) {
            Last.size += Range.size;
            return;
        }
    }
    Flushes.push_back(Range);
}

void DrainUploadFlushes(VkDevice Device) {
    auto& Flushes = GetRingState().UploadFlushes;
    if (Flushes.empty()) return;
    const VkResult Res = vkFlushMappedMemoryRanges(Device, static_cast<uint32_t>(Flushes.size()), Flushes.data());
    if (Res != VK_SUCCESS)
        Utils::TraceLog(Utils::LogLevel::Error, "vk", "Upload flush failed (%d)", static_cast<int>(Res));
    Flushes.clear();
}

void MarkActiveUploadChunkSerial(uint64_t Serial) {
    auto& R = GetRingState();
    if (R.ActiveChunk >= 0) R.Chunks[R.ActiveChunk].LastSerial = Serial;
}

void RetainUploadChunksSince(uint64_t SinceSerial) {
    const uint64_t NextSerial = GetRecordingSerial();
    for (auto& Chunk : GetRingState().Chunks) {
        if (Chunk.LastSerial >= SinceSerial) Chunk.LastSerial = std::max(Chunk.LastSerial, NextSerial);
    }
}

void ShutdownUploadChunks(VkDevice Device) {
    auto& R = GetRingState();
    for (auto& Chunk : R.Chunks) {
        vkDestroyBuffer(Device, Chunk.Buf.Handle, nullptr);
        FreeMemoryNow(Chunk.Buf.Memory);
    }
    R.Chunks.clear();
    R.UploadFlushes.clear();
    R.ActiveChunk = -1;
}

static bool SyncMapped(const Allocation& Alloc, VkDeviceSize Offset, VkDeviceSize Bytes, bool Invalidate) {
    if (!Alloc.Mapped || Offset > Alloc.Size) return false;
    if ((Alloc.Properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0u) return true;
    if (Bytes == 0u || Offset == Alloc.Size) return true;
    const auto Range = MakeMappedRange(Alloc, GetCaps().Limits.nonCoherentAtomSize, Offset, Bytes);
    const VkDevice Device = GetDevice();
    const VkResult Res =
        Invalidate ? vkInvalidateMappedMemoryRanges(Device, 1u, &Range) : vkFlushMappedMemoryRanges(Device, 1u, &Range);
    if (Res != VK_SUCCESS)
        Utils::TraceLog(Utils::LogLevel::Error, "vk", "Mapped memory sync failed (%d)", static_cast<int>(Res));
    return Res == VK_SUCCESS;
}

} // namespace Detail

bool FlushMappedMemory(const Allocation& Alloc, VkDeviceSize Offset, VkDeviceSize Bytes) {
    return Detail::SyncMapped(Alloc, Offset, Bytes, false);
}

bool InvalidateMappedMemory(const Allocation& Alloc, VkDeviceSize Offset, VkDeviceSize Bytes) {
    return Detail::SyncMapped(Alloc, Offset, Bytes, true);
}

Buffer CreateBuffer(VkDeviceSize Size, VkBufferUsageFlags Usage, MemoryUse Use) {
    const VkDevice Device = GetDevice();
    Buffer Out;
    VkBufferCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    Info.size = std::max<VkDeviceSize>(Size, 16u);
    Info.usage = Usage;
    Info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(Device, &Info, nullptr, &Out.Handle) != VK_SUCCESS) return {};

    VkMemoryDedicatedRequirements Dedicated{};
    Dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS;
    VkMemoryRequirements2 Req{};
    Req.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
    Req.pNext = &Dedicated;
    VkBufferMemoryRequirementsInfo2 Query{};
    Query.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2;
    Query.buffer = Out.Handle;
    vkGetBufferMemoryRequirements2(Device, &Query, &Req);

    VkMemoryDedicatedAllocateInfo DedInfo{};
    DedInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    DedInfo.buffer = Out.Handle;
    const bool UseDedicated = Dedicated.requiresDedicatedAllocation || Dedicated.prefersDedicatedAllocation;
    Out.Memory = AllocateMemory(Req.memoryRequirements, Use, true, UseDedicated ? &DedInfo : nullptr);
    if (!Out.Memory || vkBindBufferMemory(Device, Out.Handle, Out.Memory.Memory, Out.Memory.Offset) != VK_SUCCESS) {
        vkDestroyBuffer(Device, Out.Handle, nullptr);
        FreeMemoryNow(Out.Memory);
        return {};
    }
    Out.Size = Info.size;
    return Out;
}

void DestroyBuffer(Buffer& Buf) {
    if (Buf.Handle == VK_NULL_HANDLE) return;
    const VkBuffer Handle = Buf.Handle;
    Allocation Mem = Buf.Memory;
    Buf = {};
    DeferCleanup([Handle, Mem]() mutable {
        vkDestroyBuffer(GetDevice(), Handle, nullptr);
        FreeMemoryNow(Mem);
    });
}

UploadSpan AllocateUpload(VkDeviceSize Bytes, VkDeviceSize Alignment) {
    Alignment = std::max<VkDeviceSize>(Alignment, 16u);
    Bytes = std::max<VkDeviceSize>(Bytes, 4u);
    if (Bytes > Detail::RingChunkSize) {
        auto Buf = CreateBuffer(Bytes,
                                VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                                    VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                MemoryUse::Upload);
        if (Buf.Handle == VK_NULL_HANDLE || !Buf.Memory.Mapped) return {};
        UploadSpan Span{Buf.Handle, 0u, Bytes, Buf.Memory.Mapped, 0u};
        Detail::QueueUploadFlush(Buf.Memory, 0u, Bytes);
        DeferCleanup([Buf]() mutable {
            vkDestroyBuffer(GetDevice(), Buf.Handle, nullptr);
            FreeMemoryNow(Buf.Memory);
        });
        return Span;
    }

    auto& R = Detail::GetRingState();
    const uint64_t RecSerial = GetRecordingSerial();
    const VkDeviceSize NonCoherentAtom = GetCaps().Limits.nonCoherentAtomSize;
    for (int Attempt = 0; Attempt < 2; ++Attempt) {
        if (R.ActiveChunk >= 0) {
            auto& Chunk = R.Chunks[R.ActiveChunk];
            const bool NonCoherent = (Chunk.Buf.Memory.Properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0u;
            const VkDeviceSize Atom = NonCoherent ? NonCoherentAtom : 1u;
            const VkDeviceSize Start = Detail::AlignUp(Chunk.Used, std::max(Alignment, Atom));
            if (Start + Bytes <= Detail::RingChunkSize) {
                Chunk.Used = Detail::AlignUp(Start + Bytes, Atom);
                Chunk.LastSerial = RecSerial;
                Detail::QueueUploadFlush(Chunk.Buf.Memory, Start, Bytes);
                return {Chunk.Buf.Handle, Start, Bytes, Chunk.Buf.Memory.Mapped + Start, Chunk.Id};
            }
            Chunk.LastSerial = RecSerial;
        }
        Detail::PollCompletedSubmissions();
        const uint64_t DoneSerial = GetKnownCompletedSerial();
        int Next = -1;
        for (int I = 0; I < int(R.Chunks.size()); ++I) {
            if (I != R.ActiveChunk && R.Chunks[I].LastSerial <= DoneSerial) {
                Next = I;
                break;
            }
        }
        if (Next < 0) {
            Detail::UploadChunk Chunk;
            Chunk.Buf = CreateBuffer(Detail::RingChunkSize,
                                     VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                                         VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                                         VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                     MemoryUse::Upload);
            if (Chunk.Buf.Handle == VK_NULL_HANDLE || !Chunk.Buf.Memory.Mapped) {
                Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "Failed to allocate host-visible upload chunk");
                return {};
            }
            R.Chunks.push_back(std::move(Chunk));
            Next = int(R.Chunks.size()) - 1;
        }
        R.ActiveChunk = Next;
        R.Chunks[Next].Used = 0u;
        R.Chunks[Next].Id = ((++R.NextChunkId) << 16) | (uint64_t(Next) & 0xFFFFu);
    }
    return {};
}

bool IsUploadSpanResident(const UploadSpan& Span) {
    if (Span.ChunkId == 0u || Span.ChunkId == UINT64_MAX) return Span.ChunkId == UINT64_MAX;
    const auto& Chunks = Detail::GetRingState().Chunks;
    const uint32_t Idx = uint32_t(Span.ChunkId & 0xFFFFu);
    return Idx < Chunks.size() && Chunks[Idx].Id == Span.ChunkId;
}

bool KeepUploadSpanAlive(const UploadSpan& Span) {
    if (Span.ChunkId == 0u || Span.ChunkId == UINT64_MAX) return false;
    auto& Chunks = Detail::GetRingState().Chunks;
    const uint32_t Idx = uint32_t(Span.ChunkId & 0xFFFFu);
    if (Idx >= Chunks.size() || Chunks[Idx].Id != Span.ChunkId) return false;
    auto& Chunk = Chunks[Idx];
    const uint64_t RecSerial = GetRecordingSerial();
    if (Chunk.LastSerial >= RecSerial) return true;
    if (Chunks.size() > 2u && Chunk.LastSerial + 1u < RecSerial) return false;
    return (Chunk.LastSerial = RecSerial), true;
}

} // namespace SplatPortEngine::Renderer::Vulkan
