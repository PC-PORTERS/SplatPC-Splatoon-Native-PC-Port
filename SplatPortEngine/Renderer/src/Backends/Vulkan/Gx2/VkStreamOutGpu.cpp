#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStreamOutRing.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace StreamOutMirrorDetail {
struct GpuMirror {
    uint32_t Addr{0};
    uint32_t Size{0};
    uint64_t CpuWritten{Renderer::Gx2::WriteUntracked};
    uint64_t GuestWritten{0};
    uint64_t GuestHash{0};
    uint64_t LastUseSerial{0};
    ::SplatPortEngine::Renderer::Vulkan::Buffer Buf{};
    bool Valid{false};
    bool HasGuestHash{false};
};

std::array<GpuMirror, 128> Mirrors{};
std::array<uint64_t, 2> ActiveMask{};
uint32_t ActiveCount{0};
uint32_t MinAddr{UINT32_MAX};
uint64_t MaxEnd{0};

inline void SetMirrorActive(size_t Idx, bool Active) {
    if (Active)
        ActiveMask[Idx >> 6] |= (1ull << (Idx & 63u));
    else
        ActiveMask[Idx >> 6] &= ~(1ull << (Idx & 63u));
}

inline void RebuildBounds() {
    uint32_t MinA = UINT32_MAX;
    uint64_t MaxE = 0u;
    for (size_t Word = 0u; Word < 2u; ++Word) {
        for (uint64_t Mask = ActiveMask[Word]; Mask != 0u; Mask &= Mask - 1u) {
            const auto& M = Mirrors[(Word << 6) + static_cast<size_t>(std::countr_zero(Mask))];
            MinA = std::min(MinA, M.Addr);
            MaxE = std::max(MaxE, uint64_t(M.Addr) + M.Size);
        }
    }
    MinAddr = MinA;
    MaxEnd = MaxE;
}
} // namespace StreamOutMirrorDetail

bool HasGpuStreamouts() {
    return StreamOutMirrorDetail::ActiveCount != 0u;
}

void EmitStreamoutMirrorBarrier(VkCommandBuffer Cb) {
    VkMemoryBarrier2 MemBar{};
    MemBar.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    MemBar.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    MemBar.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    MemBar.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT |
                          VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    MemBar.dstAccessMask =
        VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT;
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.memoryBarrierCount = 1u;
    Dep.pMemoryBarriers = &MemBar;
    vkCmdPipelineBarrier2(Cb, &Dep);
}

bool CopyStreamoutToGpuMirror(VkCommandBuffer Cb, uint8_t* Mem, uint32_t Addr, uint32_t Size, uint32_t Off,
                              uint32_t CopyBytes, VkBuffer SrcBuffer, VkDeviceSize SrcBaseOffset) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    if (!Addr || !Size) return false;
    auto& StateRef = State();
    auto& Mirrors = StreamOutMirrorDetail::Mirrors;
    StreamOutMirrorDetail::GpuMirror* Slot = nullptr;
    StreamOutMirrorDetail::GpuMirror* Evict = nullptr;
    for (auto& M : Mirrors) {
        if (M.Valid && M.Addr == Addr) {
            Slot = &M;
            break;
        }
        if (!M.Valid && !Slot) Slot = &M;
        if (!Evict || M.LastUseSerial < Evict->LastUseSerial) Evict = &M;
    }
    if (!Slot) Slot = Evict;
    const bool WasValid = Slot->Valid;
    const uint64_t OverlapEnd = uint64_t(Addr) + Size;
    bool BoundsDirty = false;
    for (size_t I = 0u; I < Mirrors.size(); ++I) {
        auto& M = Mirrors[I];
        if (!M.Valid || &M == Slot) continue;
        if (uint64_t(M.Addr) < OverlapEnd && uint64_t(M.Addr) + M.Size > Addr) {
            M.Valid = false;
            StreamOutMirrorDetail::SetMirrorActive(I, false);
            if (StreamOutMirrorDetail::ActiveCount > 0u) --StreamOutMirrorDetail::ActiveCount;
            BoundsDirty = true;
        }
    }
    const bool NeedsInit = (!Slot->Valid || Slot->Addr != Addr || Slot->Size != Size);
    const bool Reallocated = (Slot->Buf.Size < Size);
    if (Reallocated) {
        const VkDeviceSize AllocBytes = (VkDeviceSize(std::max(Size, 4096u)) + 4095u) & ~VkDeviceSize(4095u);
        Vk::DestroyBuffer(Slot->Buf);
        Slot->Buf =
            Vk::CreateBuffer(AllocBytes,
                             VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                                 VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                             Vk::MemoryUse::DeviceLocal);
    }
    if (!Slot->Buf.Handle) return false;

    const VkDeviceSize CurSerial = Vk::GetRecordingSerial();
    if (!Reallocated && Slot->LastUseSerial != 0u && Slot->LastUseSerial == CurSerial) {
        VkMemoryBarrier2 WarBar{};
        WarBar.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        WarBar.srcStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT |
                              VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                              VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        WarBar.srcAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT |
                               VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        WarBar.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        WarBar.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        VkDependencyInfo WarDep{};
        WarDep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        WarDep.memoryBarrierCount = 1u;
        WarDep.pMemoryBarriers = &WarBar;
        vkCmdPipelineBarrier2(Cb, &WarDep);
    }

    bool Copied = false;
    const uint32_t SafeOff = std::min(Off, Size);
    const uint32_t SafeCopy = std::min(CopyBytes, Size - SafeOff);
    const uint32_t TailOff = SafeOff + SafeCopy;
    const uint32_t TailBytes = Size - TailOff;
    if (NeedsInit && (SafeOff > 0u || TailBytes > 0u) && Mem && MemoryAccessible(Mem, Addr, Size)) {
        const uint32_t InitTotal = SafeOff + TailBytes;
        const Vk::UploadSpan Init = Vk::AllocateUpload(InitTotal, 16u);
        if (Init.Data) {
            std::array<VkBufferCopy, 2> Copies{};
            uint32_t CopyCount = 0u;
            uint32_t UploadCursor = 0u;
            if (SafeOff > 0u) {
                std::memcpy(Init.Data, Mem + Addr, SafeOff);
                Copies[CopyCount++] = {Init.Offset, 0u, SafeOff};
                UploadCursor += SafeOff;
            }
            if (TailBytes > 0u) {
                std::memcpy(static_cast<uint8_t*>(Init.Data) + UploadCursor, Mem + Addr + TailOff, TailBytes);
                Copies[CopyCount++] = {Init.Offset + UploadCursor, TailOff, TailBytes};
            }
            vkCmdCopyBuffer(Cb, Init.BufferHandle, Slot->Buf.Handle, CopyCount, Copies.data());
            Copied = true;
        }
    }

    if (SafeCopy > 0u && SafeOff + SafeCopy <= Slot->Buf.Size) {
        const VkBufferCopy Copy{SrcBaseOffset + SafeOff, SafeOff, SafeCopy};
        vkCmdCopyBuffer(Cb, SrcBuffer, Slot->Buf.Handle, 1u, &Copy);
        Copied = true;
    }
    Slot->Addr = Addr;
    Slot->Size = Size;
    Slot->CpuWritten = Mem ? Renderer::Gx2::WriteGeneration(Mem, Addr, Size) : Renderer::Gx2::WriteUntracked;
    Slot->GuestWritten = (Mem && ::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled())
                             ? ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(Addr, Size)
                             : 0u;
    Slot->HasGuestHash = (Mem && MemoryAccessible(Mem, Addr, Size));
    Slot->GuestHash = Slot->HasGuestHash ? ::SplatPortEngine::Utils::HashBytes(Mem + Addr, Size) : 0u;
    Slot->LastUseSerial = CurSerial;
    Slot->Valid = true;
    StreamOutMirrorDetail::SetMirrorActive(static_cast<size_t>(Slot - Mirrors.data()), true);
    if (!WasValid) ++StreamOutMirrorDetail::ActiveCount;
    if (BoundsDirty || WasValid) {
        StreamOutMirrorDetail::RebuildBounds();
    } else {
        StreamOutMirrorDetail::MinAddr = std::min(StreamOutMirrorDetail::MinAddr, Addr);
        StreamOutMirrorDetail::MaxEnd = std::max(StreamOutMirrorDetail::MaxEnd, uint64_t(Addr) + Size);
    }
    ++StateRef.StreamoutGen;
    InvalidateVertexCache(Addr, Size);
    InvalidateIndexCache(Addr, Size);
    InvalidateUniformCache(Addr, Size);
    return Copied;
}

bool TryResolveGpuStreamoutBuffer(uint8_t* Mem, uint32_t Addr, uint32_t Size, VkBuffer& OutBuf,
                                  VkDeviceSize& OutOffset) {
    if (!Addr || !Size || StreamOutMirrorDetail::ActiveCount == 0u) return false;
    const uint64_t End = uint64_t(Addr) + Size;
    if (Addr < StreamOutMirrorDetail::MinAddr || End > StreamOutMirrorDetail::MaxEnd) return false;
    bool BoundsDirty = false;
    for (size_t Word = 0u; Word < 2u; ++Word) {
        for (uint64_t Mask = StreamOutMirrorDetail::ActiveMask[Word]; Mask != 0u; Mask &= Mask - 1u) {
            const size_t Idx = (Word << 6) + static_cast<size_t>(std::countr_zero(Mask));
            auto& M = StreamOutMirrorDetail::Mirrors[Idx];
            if (!M.Valid || !M.Buf.Handle) continue;
            if (Addr < M.Addr || End > uint64_t(M.Addr) + M.Size) continue;
            bool Stale = false;
            if (M.CpuWritten != Renderer::Gx2::WriteUntracked && Mem) {
                const uint64_t Cur = Renderer::Gx2::WriteGeneration(Mem, M.Addr, M.Size);
                Stale = (Cur == Renderer::Gx2::WriteUntracked || Cur > M.CpuWritten);
            } else if (::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled() && Mem &&
                       ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(M.Addr, M.Size) != M.GuestWritten) {
                Stale = true;
            }
            if (!Stale && M.HasGuestHash && Mem && MemoryAccessible(Mem, M.Addr, M.Size) &&
                ::SplatPortEngine::Utils::HashBytes(Mem + M.Addr, M.Size) != M.GuestHash) {
                Stale = true;
            }
            if (Stale) {
                M.Valid = false;
                StreamOutMirrorDetail::SetMirrorActive(Idx, false);
                if (StreamOutMirrorDetail::ActiveCount > 0u) --StreamOutMirrorDetail::ActiveCount;
                ++State().StreamoutGen;
                BoundsDirty = true;
                continue;
            }
            if (BoundsDirty) StreamOutMirrorDetail::RebuildBounds();
            M.LastUseSerial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
            OutBuf = M.Buf.Handle;
            OutOffset = Addr - M.Addr;
            return true;
        }
    }
    if (BoundsDirty) StreamOutMirrorDetail::RebuildBounds();
    return false;
}

void InvalidateGpuStreamoutRange(uint32_t Addr, uint32_t Size) {
    if (!Addr || !Size || StreamOutMirrorDetail::ActiveCount == 0u) return;
    if (Size == 0xFFFFFFFFu) {
        for (auto& M : StreamOutMirrorDetail::Mirrors) M.Valid = false;
        StreamOutMirrorDetail::ActiveMask = {};
        StreamOutMirrorDetail::ActiveCount = 0u;
        StreamOutMirrorDetail::MinAddr = UINT32_MAX;
        StreamOutMirrorDetail::MaxEnd = 0u;
        ++State().StreamoutGen;
        return;
    }
    const uint64_t End = uint64_t(Addr) + Size;
    if (End <= StreamOutMirrorDetail::MinAddr || Addr >= StreamOutMirrorDetail::MaxEnd) return;
    bool BoundsDirty = false;
    for (size_t Word = 0u; Word < 2u; ++Word) {
        for (uint64_t Mask = StreamOutMirrorDetail::ActiveMask[Word]; Mask != 0u; Mask &= Mask - 1u) {
            const size_t Idx = (Word << 6) + static_cast<size_t>(std::countr_zero(Mask));
            auto& M = StreamOutMirrorDetail::Mirrors[Idx];
            if (!M.Valid) continue;
            if (uint64_t(M.Addr) < End && uint64_t(M.Addr) + M.Size > Addr) {
                M.Valid = false;
                StreamOutMirrorDetail::SetMirrorActive(Idx, false);
                if (StreamOutMirrorDetail::ActiveCount > 0u) --StreamOutMirrorDetail::ActiveCount;
                ++State().StreamoutGen;
                BoundsDirty = true;
            }
        }
    }
    if (BoundsDirty) StreamOutMirrorDetail::RebuildBounds();
}

void WritebackStreamoutEntry(uint8_t* Mem, uint32_t Addr, uint32_t Offset, uint32_t End, uint32_t Stride,
                             const std::vector<uint8_t>& Words, const uint8_t* Mapped) {
    for (uint32_t Byte = Offset; Byte < End;) {
        const uint32_t Word = ((Byte - Offset) % Stride) / 4u;
        if (Word >= Words.size() || !Words[Word]) {
            Byte += 4u;
            continue;
        }
        const uint32_t Start = Byte;
        for (Byte += 4u; Byte < End; Byte += 4u) {
            const uint32_t Next = ((Byte - Offset) % Stride) / 4u;
            if (Next >= Words.size() || !Words[Next]) break;
        }
        WriteGuestMemory(Mem, Addr + Start, Mapped + Start, Byte - Start);
    }
}

void ShutdownGpuStreamoutMirrors() {
    for (auto& M : StreamOutMirrorDetail::Mirrors) {
        ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(M.Buf);
        M = {};
    }
    StreamOutMirrorDetail::ActiveMask = {};
    StreamOutMirrorDetail::ActiveCount = 0u;
    StreamOutMirrorDetail::MinAddr = UINT32_MAX;
    StreamOutMirrorDetail::MaxEnd = 0u;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
