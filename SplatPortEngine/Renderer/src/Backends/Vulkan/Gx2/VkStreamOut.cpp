#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStreamOutRing.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

bool DrawWithStreamout(VkCommandBuffer Cb, uint8_t* Mem, Program& Prog, VkPrimitiveTopology Topology, uint32_t Vertices,
                       uint32_t Instances, const IndexStream& Indices, uint32_t FirstVertex, bool Xfb) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    auto& R = StreamOutDetail::RingState();
    R.LastMem = Mem;
    const uint32_t Mask = Prog.Info[0].StreamoutMask;
    auto& S = State();
    if (!Mask || !(S.Regs[0xA2ACu] & 1u) || Xfb || Prog.Rect || !Vk::GetCaps().TransformFeedback) return false;
    if ((S.Regs[0xA2C8u] & Mask) != Mask || !StreamOutDetail::EnsureRings()) return false;

    if (R.ActiveCount > 0u) FlushCompletedStreamouts(Mem);
    if (R.ActiveCount >= StreamOutDetail::MaxBatch) FlushStreamouts(Mem);

    size_t Idx = StreamOutDetail::MaxBatch;
    for (size_t K = 0u; K < StreamOutDetail::MaxBatch; ++K) {
        const size_t Cand = (R.NextSlot + K) % StreamOutDetail::MaxBatch;
        if (!R.Entries[Cand].Active) {
            Idx = Cand;
            break;
        }
    }
    if (Idx == StreamOutDetail::MaxBatch) return false;
    R.NextSlot = (Idx + 1u) % StreamOutDetail::MaxBatch;

    uint64_t Assembled = Vertices;
    if (Topology == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP)
        Assembled = Vertices > 1u ? uint64_t(Vertices - 1u) * 2u : 0u;
    else if (Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN)
        Assembled = Vertices > 2u ? uint64_t(Vertices - 2u) * 3u : 0u;

    auto& Entry = R.Entries[Idx];
    Entry.Mask = Mask;
    Entry.Count = 0u;
    Entry.Info = &Prog.Info[0];
    std::array<VkBuffer, 4> Buffers{}, Counters{};
    std::array<VkDeviceSize, 4> BufOffsets{}, Ranges{}, CtrOffsets{};
    for (unsigned I = 0u; I < 4u; ++I) {
        if (!(Mask & (1u << I))) continue;
        Entry.Count = I + 1u;
        const uint32_t Addr = S.Regs[0xA2B6u + I * 4u] << 8, Size = S.Regs[0xA2B4u + I * 4u] << 2;
        const uint32_t Off = S.Regs[0xA2B7u + I * 4u], Stride = Entry.Info->StreamoutStrides[I];
        const uint64_t Cap = std::max<uint64_t>(Size, uint64_t(Off) + Assembled * Instances * Stride);
        const VkDeviceSize CapAligned = (Cap + 255u) & ~VkDeviceSize(255u);
        if (!Addr || !Size || !MemoryAccessible(Mem, Addr, Size) || (Off & 3u) || !Stride ||
            Stride > R.TfLimits.maxTransformFeedbackBufferDataStride ||
            CapAligned > R.TfLimits.maxTransformFeedbackBufferSize || CapAligned > UINT32_MAX) {
            return false;
        }
        const VkDeviceSize CtrOff = (Idx * 4u + I) * StreamOutDetail::CounterStride;
        std::memcpy(R.CounterRing.Memory.Mapped + CtrOff, &Off, 4u);
        if (!Vk::FlushMappedMemory(R.CounterRing.Memory, CtrOff, 4u)) return false;

        if (CapAligned > (StreamOutDetail::XfbRingBytes - StreamOutDetail::RingGuardBytes)) {
            Entry.Oversize[I] = Vk::CreateBuffer(
                CapAligned, VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                Vk::MemoryUse::Readback);
            if (!Entry.Oversize[I].Handle) return false;
            Entry.RingOffset[I] = 0u;
            Entry.RingBytes[I] = CapAligned;
            Buffers[I] = Entry.Oversize[I].Handle;
        } else {
            if (R.XfbCursor + CapAligned > StreamOutDetail::XfbRingBytes) R.XfbCursor = StreamOutDetail::RingGuardBytes;
            const VkDeviceSize Start = R.XfbCursor, End = Start + CapAligned;
            if (StreamOutDetail::RangeOverlapsActive(Start, End)) FlushStreamouts(Mem);
            R.XfbCursor = End;
            Entry.RingOffset[I] = Start;
            Entry.RingBytes[I] = CapAligned;
            Buffers[I] = R.XfbRing.Handle;
        }
        BufOffsets[I] = Entry.RingOffset[I];
        Ranges[I] = CapAligned;
        Entry.Addresses[I] = Addr;
        Entry.Sizes[I] = Size;
        Entry.Offsets[I] = Off;
        Entry.MemHashes[I] = ::SplatPortEngine::Utils::HashBytes(Mem + Addr, Size);
        Counters[I] = R.CounterRing.Handle;
        CtrOffsets[I] = CtrOff;
    }
    for (unsigned I = 0u; I < Entry.Count; ++I) {
        if (Mask & (1u << I)) continue;
        Buffers[I] = R.XfbRing.Handle;
        BufOffsets[I] = VkDeviceSize(I) * 256u;
        Ranges[I] = 256u;
        Counters[I] = R.CounterRing.Handle;
        CtrOffsets[I] = (Idx * 4u + I) * StreamOutDetail::CounterStride;
    }

    vkCmdBindTransformFeedbackBuffersEXT(Cb, 0u, Entry.Count, Buffers.data(), BufOffsets.data(), Ranges.data());
    vkCmdBeginTransformFeedbackEXT(Cb, 0u, Entry.Count, Counters.data(), CtrOffsets.data());
    if (Indices.Indexed) {
        BindIndexStream(Cb, Indices.Span.BufferHandle, Indices.Span.Offset, Indices.Type);
        vkCmdDrawIndexed(Cb, Indices.Count, Instances, 0u, int32_t(FirstVertex), 0u);
    } else {
        vkCmdDraw(Cb, Vertices, Instances, FirstVertex, 0u);
    }
    vkCmdEndTransformFeedbackEXT(Cb, 0u, Entry.Count, Counters.data(), CtrOffsets.data());
    EndRendering();

    VkMemoryBarrier2 MemBar{};
    MemBar.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    MemBar.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT;
    MemBar.srcAccessMask =
        VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT;
    MemBar.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    MemBar.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.memoryBarrierCount = 1u;
    Dep.pMemoryBarriers = &MemBar;
    vkCmdPipelineBarrier2(Cb, &Dep);

    bool CopiedAny = false;
    for (unsigned I = 0u; I < Entry.Count; ++I) {
        if (!(Mask & (1u << I))) continue;
        const uint32_t Exp = Entry.Offsets[I] + uint32_t(Assembled * Instances * Entry.Info->StreamoutStrides[I]);
        S.Regs[0xA2B7u + I * 4u] = Entry.Expected[I] = std::min(Exp, Entry.Sizes[I]);
        const uint32_t CopyBytes = Entry.Expected[I] > Entry.Offsets[I] ? Entry.Expected[I] - Entry.Offsets[I] : 0u;
        const VkBuffer SrcBuf = Entry.Oversize[I].Handle ? Entry.Oversize[I].Handle : R.XfbRing.Handle;
        if (CopyStreamoutToGpuMirror(Cb, Mem, Entry.Addresses[I], Entry.Sizes[I], Entry.Offsets[I], CopyBytes, SrcBuf,
                                     Entry.RingOffset[I])) {
            CopiedAny = true;
        }
    }
    if (CopiedAny) EmitStreamoutMirrorBarrier(Cb);
    Entry.SubmitSerial = Vk::GetRecordingSerial();
    Entry.Active = true;
    R.ActiveMask |= (1ull << Idx);
    for (unsigned I = 0u; I < Entry.Count; ++I) {
        if ((Mask & (1u << I)) && Entry.Sizes[I]) {
            R.MinAddr = std::min(R.MinAddr, Entry.Addresses[I]);
            R.MaxEnd = std::max(R.MaxEnd, uint64_t(Entry.Addresses[I]) + Entry.Sizes[I]);
        }
    }
    ++R.ActiveCount;
    return true;
}

void ShutdownStreamouts() {
    auto& R = StreamOutDetail::RingState();
    for (auto& E : R.Entries) StreamOutDetail::RetireEntry(E);
    R.NextSlot = 0u;
    R.ActiveCount = 0u;
    R.ActiveMask = 0u;
    R.MinAddr = UINT32_MAX;
    R.MaxEnd = 0u;
    R.XfbCursor = StreamOutDetail::RingGuardBytes;
    ShutdownGpuStreamoutMirrors();
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(R.XfbRing);
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(R.CounterRing);
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(R.ReadbackScratch);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {
void FlushPendingStreamouts(uint8_t* Mem) {
    if (Internal::HasPendingStreamouts()) Internal::FlushStreamouts(Mem);
}
} // namespace SplatPortEngine::Renderer::Backends::Gx2
