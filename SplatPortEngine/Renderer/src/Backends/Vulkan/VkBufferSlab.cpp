#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkBufferSlabDetail.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

namespace SlabDetail {

VkDeviceSize AlignUpSize(VkDeviceSize Value, VkDeviceSize Align) {
    return (Value + Align - 1u) / Align * Align;
}

bool TrySuballocate(uint32_t& OutSlabIndex, uint32_t& OutGen, VkBuffer& OutBuf, VkDeviceSize& OutOffset,
                    Allocation*& OutBackingMem, uint8_t*& OutMapped, VkDeviceSize Size, VkDeviceSize Alignment) {
    auto& S = GetSlabState();
    for (uint32_t I = 0u; I < uint32_t(S.Slabs.size()); ++I) {
        auto& Slab = S.Slabs[I];
        if (!Slab.Buf.Handle) continue;
        for (size_t F = 0u; F < Slab.Free.size(); ++F) {
            const FreeRange R = Slab.Free[F];
            const VkDeviceSize Aligned = AlignUpSize(R.Offset, Alignment);
            const VkDeviceSize Pad = Aligned - R.Offset;
            if (Pad > R.Size || (R.Size - Pad) < Size) continue;
            Slab.Free.erase(Slab.Free.begin() + ptrdiff_t(F));
            if (Pad > 0u) CoalesceFreeRange(Slab.Free, R.Offset, Pad);
            const VkDeviceSize Tail = (R.Offset + R.Size) - (Aligned + Size);
            if (Tail > 0u) CoalesceFreeRange(Slab.Free, Aligned + Size, Tail);
            OutSlabIndex = I;
            OutGen = Slab.Generation;
            OutBuf = Slab.Buf.Handle;
            OutOffset = Aligned;
            OutBackingMem = &Slab.Buf.Memory;
            OutMapped = Slab.Buf.Memory.Mapped ? (Slab.Buf.Memory.Mapped + Aligned) : nullptr;
            return true;
        }
    }
    BufferSlab Fresh;
    Fresh.Buf = CreateBuffer(SlabSize, SlabUsage, MemoryUse::DeviceLocalMapped);
    if (!Fresh.Buf.Handle) return false;
    uint32_t Idx = 0u;
    while (Idx < uint32_t(S.Slabs.size()) && S.Slabs[Idx].Buf.Handle) ++Idx;
    const uint32_t BaseGen = uint32_t(S.Epoch + Idx + 1u);
    Fresh.Generation = (Idx < S.Slabs.size()) ? std::max(S.Slabs[Idx].Generation + 1u, BaseGen) : BaseGen;
    const VkDeviceSize Tail = SlabSize - Size;
    if (Tail > 0u) Fresh.Free.push_back({Size, Tail});
    if (Idx < S.Slabs.size()) {
        S.Slabs[Idx] = std::move(Fresh);
    } else {
        S.Slabs.push_back(std::move(Fresh));
    }
    auto& Stored = S.Slabs[Idx];
    OutSlabIndex = Idx;
    OutGen = Stored.Generation;
    OutBuf = Stored.Buf.Handle;
    OutOffset = 0u;
    OutBackingMem = &Stored.Buf.Memory;
    OutMapped = Stored.Buf.Memory.Mapped;
    return true;
}

} // namespace SlabDetail

SlabAlloc AllocateBufferSlab(const void* Data, VkDeviceSize CopySize, VkDeviceSize StorageSize,
                             VkDeviceSize Alignment) {
    if (!Data && CopySize > 0u) return {};
    Alignment = std::max<VkDeviceSize>(Alignment, 16u);
    StorageSize = std::max<VkDeviceSize>(StorageSize, std::max<VkDeviceSize>(CopySize, 16u));
    const VkDeviceSize BlockSize = SlabDetail::AlignUpSize(StorageSize, Alignment);

    SlabAlloc Out{};
    if (BlockSize > SlabDetail::MaxSuballocSize) {
        Buffer Ded = CreateBuffer(BlockSize, SlabDetail::SlabUsage, MemoryUse::DeviceLocalMapped);
        if (!Ded.Handle) return {};
        if (Ded.Memory.Mapped) {
            if (CopySize > 0u) std::memcpy(Ded.Memory.Mapped, Data, size_t(CopySize));
            if (StorageSize > CopySize) std::memset(Ded.Memory.Mapped + CopySize, 0, size_t(StorageSize - CopySize));
            if ((Ded.Memory.Properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0u) {
                Detail::QueueUploadFlush(Ded.Memory, 0u, StorageSize);
            }
        } else {
            const UploadSpan Staging = AllocateUpload(StorageSize, 16u);
            if (!Staging.Data) {
                DestroyBuffer(Ded);
                return {};
            }
            if (CopySize > 0u) std::memcpy(Staging.Data, Data, size_t(CopySize));
            if (StorageSize > CopySize) std::memset(Staging.Data + CopySize, 0, size_t(StorageSize - CopySize));
            const VkBufferCopy Region{Staging.Offset, 0u, StorageSize};
            vkCmdCopyBuffer(GetPrologueCommandBuffer(), Staging.BufferHandle, Ded.Handle, 1u, &Region);
            NotePrologueWrite();
        }
        SlabDetail::GetSlabState().TotalAllocatedBytes += BlockSize;
        Out.Buffer = Ded.Handle;
        Out.Offset = 0u;
        Out.AlignedSize = BlockSize;
        Out.DedicatedMemory = Ded.Memory;
        return Out;
    }

    Allocation* BackingMem = nullptr;
    uint8_t* Mapped = nullptr;
    if (!SlabDetail::TrySuballocate(Out.SlabIndex, Out.Generation, Out.Buffer, Out.Offset, BackingMem, Mapped,
                                    BlockSize, Alignment)) {
        return {};
    }
    Out.AlignedSize = BlockSize;
    SlabDetail::GetSlabState().TotalAllocatedBytes += BlockSize;

    if (Mapped) {
        if (CopySize > 0u) std::memcpy(Mapped, Data, size_t(CopySize));
        if (StorageSize > CopySize) std::memset(Mapped + CopySize, 0, size_t(StorageSize - CopySize));
        if (BackingMem && (BackingMem->Properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0u) {
            Detail::QueueUploadFlush(*BackingMem, Out.Offset, StorageSize);
        }
        return Out;
    }

    const UploadSpan Staging = AllocateUpload(StorageSize, 16u);
    if (!Staging.Data) {
        FreeBufferSlab(Out, GetKnownCompletedSerial());
        return {};
    }
    if (CopySize > 0u) std::memcpy(Staging.Data, Data, size_t(CopySize));
    if (StorageSize > CopySize) std::memset(Staging.Data + CopySize, 0, size_t(StorageSize - CopySize));
    const VkBufferCopy Region{Staging.Offset, Out.Offset, StorageSize};
    vkCmdCopyBuffer(GetPrologueCommandBuffer(), Staging.BufferHandle, Out.Buffer, 1u, &Region);
    NotePrologueWrite();
    return Out;
}

void FreeBufferSlab(SlabAlloc& Alloc, uint64_t LastUsedSerial) {
    if (!Alloc) return;
    const auto& S = SlabDetail::GetSlabState();
    const uint64_t Epoch = S.Epoch;
    const uint32_t Idx = Alloc.SlabIndex;
    const uint32_t Gen = Alloc.Generation;
    const VkDeviceSize Offset = Alloc.Offset;
    const VkDeviceSize Size = Alloc.AlignedSize;
    const VkBuffer Handle = Alloc.Buffer;
    Allocation DedMem = Alloc.DedicatedMemory;
    Alloc = {};

    if (DedMem) {
        DeferCleanup([Epoch, Handle, DedMem, Size]() mutable {
            vkDestroyBuffer(GetDevice(), Handle, nullptr);
            FreeMemoryNow(DedMem);
            auto& St = SlabDetail::GetSlabState();
            if (St.Epoch == Epoch) {
                St.TotalAllocatedBytes = (St.TotalAllocatedBytes >= Size) ? (St.TotalAllocatedBytes - Size) : 0u;
            }
        });
        return;
    }

    if (LastUsedSerial <= GetKnownCompletedSerial()) {
        SlabDetail::ReturnRangeNow(Epoch, Idx, Gen, Offset, Size);
        return;
    }
    DeferCleanup([Epoch, Idx, Gen, Offset, Size]() { SlabDetail::ReturnRangeNow(Epoch, Idx, Gen, Offset, Size); });
}

} // namespace SplatPortEngine::Renderer::Vulkan
