#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace StreamOutDetail {
constexpr size_t MaxBatch = 16;

struct BatchEntry {
    std::array<::SplatPortEngine::Renderer::Vulkan::Buffer, 4> Data{};
    std::array<::SplatPortEngine::Renderer::Vulkan::Buffer, 4> Counter{};
    std::array<uint32_t, 4> Addresses{};
    std::array<uint32_t, 4> Sizes{};
    std::array<uint32_t, 4> Offsets{};
    std::array<uint32_t, 4> Expected{};
    uint32_t Mask{0};
    uint32_t Count{0};
    const R700TranslationInfo* Info{nullptr};
};

std::array<BatchEntry, MaxBatch> Entries{};
std::array<std::array<::SplatPortEngine::Renderer::Vulkan::Buffer, 4>, MaxBatch> PoolData{};
std::array<std::array<::SplatPortEngine::Renderer::Vulkan::Buffer, 4>, MaxBatch> PoolCounter{};
size_t PendingCount{0};
uint8_t* LastMem{nullptr};
VkPhysicalDeviceTransformFeedbackPropertiesEXT TfLimits{};
bool TfLimitsValid{false};
} // namespace StreamOutDetail

bool HasPendingStreamouts() {
    return StreamOutDetail::PendingCount > 0;
}

void FlushStreamouts(uint8_t* Mem) {
    if (!StreamOutDetail::PendingCount) return;
    if (!Mem) Mem = StreamOutDetail::LastMem;
    if (!Mem || !::SplatPortEngine::Renderer::Vulkan::FinishCommands()) return;
    auto& S = State();

    for (size_t B = 0; B < StreamOutDetail::PendingCount; ++B) {
        auto& E = StreamOutDetail::Entries[B];
        for (unsigned I = 0; I < E.Count; ++I) {
            if (!(E.Mask & (1u << I))) continue;
            if (!::SplatPortEngine::Renderer::Vulkan::InvalidateMappedMemory(E.Counter[I].Memory) ||
                !::SplatPortEngine::Renderer::Vulkan::InvalidateMappedMemory(E.Data[I].Memory)) {
                continue;
            }
            uint32_t Written = 0;
            std::memcpy(&Written, E.Counter[I].Memory.Mapped, 4);
            if (Written < E.Offsets[I] || Written > E.Data[I].Size) continue;
            const uint32_t End = std::min(Written, E.Sizes[I]);
            const uint32_t Stride = E.Info->StreamoutStrides[I];
            const auto& Words = E.Info->StreamoutWrittenWords[I];
            for (uint32_t Byte = E.Offsets[I]; Byte < End;) {
                const uint32_t Word = ((Byte - E.Offsets[I]) % Stride) / 4u;
                if (Word >= Words.size() || !Words[Word]) {
                    Byte += 4u;
                    continue;
                }
                const uint32_t Start = Byte;
                Byte += 4u;
                while (Byte < End) {
                    const uint32_t Next = ((Byte - E.Offsets[I]) % Stride) / 4u;
                    if (Next >= Words.size() || !Words[Next]) break;
                    Byte += 4u;
                }
                WriteGuestMemory(Mem, E.Addresses[I] + Start, E.Data[I].Memory.Mapped + Start, Byte - Start);
            }
            if (End > E.Offsets[I]) InvalidateTextures(E.Addresses[I] + E.Offsets[I], End - E.Offsets[I]);
            if (S.Regs[0xA2B7u + I * 4u] == E.Expected[I]) S.Regs[0xA2B7u + I * 4u] = Written;
        }
    }
    StreamOutDetail::PendingCount = 0;
}

void FlushStreamoutsIfOverlaps(uint8_t* Mem, uint32_t Address, uint64_t Size) {
    if (!StreamOutDetail::PendingCount || !Address || !Size) return;
    const uint64_t End = uint64_t(Address) + Size;
    for (size_t B = 0; B < StreamOutDetail::PendingCount; ++B) {
        const auto& E = StreamOutDetail::Entries[B];
        for (unsigned I = 0; I < E.Count; ++I) {
            if ((E.Mask & (1u << I)) && E.Sizes[I] && uint64_t(E.Addresses[I]) < End &&
                uint64_t(E.Addresses[I]) + E.Sizes[I] > Address) {
                FlushStreamouts(Mem);
                return;
            }
        }
    }
}

bool DrawWithStreamout(VkCommandBuffer Cb, uint8_t* Mem, Program& Prog, VkPrimitiveTopology Topology, uint32_t Vertices,
                       uint32_t Instances, const IndexStream& Indices, uint32_t FirstVertex, bool Xfb) {
    StreamOutDetail::LastMem = Mem;
    const uint32_t Mask = Prog.Info[0].StreamoutMask;
    auto& S = State();
    if (!Mask || !(S.Regs[0xA2ACu] & 1u) || Xfb || Prog.Rect ||
        !::SplatPortEngine::Renderer::Vulkan::GetCaps().TransformFeedback)
        return false;
    if ((S.Regs[0xA2C8u] & Mask) != Mask) return false;
    if (StreamOutDetail::PendingCount >= StreamOutDetail::MaxBatch) FlushStreamouts(Mem);

    if (!StreamOutDetail::TfLimitsValid) {
        StreamOutDetail::TfLimits.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT;
        VkPhysicalDeviceProperties2 Props{};
        Props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        Props.pNext = &StreamOutDetail::TfLimits;
        vkGetPhysicalDeviceProperties2(::SplatPortEngine::Renderer::Vulkan::GetPhysicalDevice(), &Props);
        StreamOutDetail::TfLimitsValid = true;
    }

    uint64_t Assembled = Vertices;
    if (Topology == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP)
        Assembled = Vertices > 1u ? uint64_t(Vertices - 1u) * 2u : 0u;
    else if (Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN)
        Assembled = Vertices > 2u ? uint64_t(Vertices - 2u) * 3u : 0u;

    const size_t Idx = StreamOutDetail::PendingCount;
    auto& Entry = StreamOutDetail::Entries[Idx];
    Entry.Mask = Mask;
    Entry.Count = 0;
    Entry.Info = &Prog.Info[0];

    std::array<VkBuffer, 4> Buffers{};
    std::array<VkDeviceSize, 4> ZeroOff{};
    std::array<VkDeviceSize, 4> Ranges{};
    std::array<VkBuffer, 4> Counters{};
    unsigned First = 0;
    for (unsigned I = 0; I < 4u; ++I) {
        if (!(Mask & (1u << I))) continue;
        if (!Entry.Count) First = I;
        Entry.Count = I + 1u;
        const uint32_t Addr = S.Regs[0xA2B6u + I * 4u] << 8;
        const uint32_t Size = S.Regs[0xA2B4u + I * 4u] << 2;
        const uint32_t Off = S.Regs[0xA2B7u + I * 4u];
        const uint32_t Stride = Entry.Info->StreamoutStrides[I];
        const uint64_t Cap = std::max<uint64_t>(Size, uint64_t(Off) + Assembled * Instances * Stride);
        if (!Addr || !Size || !MemoryAccessible(Mem, Addr, Size) || (Off & 3u) || !Stride ||
            Stride > StreamOutDetail::TfLimits.maxTransformFeedbackBufferDataStride ||
            Cap > StreamOutDetail::TfLimits.maxTransformFeedbackBufferSize || Cap > UINT32_MAX) {
            return false;
        }
        auto& BData = StreamOutDetail::PoolData[Idx][I];
        auto& BCtr = StreamOutDetail::PoolCounter[Idx][I];
        if (BData.Size < Cap) {
            ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(BData);
            BData = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
                Cap, VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT,
                ::SplatPortEngine::Renderer::Vulkan::MemoryUse::Readback);
        }
        if (!BCtr.Handle) {
            BCtr = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
                4, VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT_EXT,
                ::SplatPortEngine::Renderer::Vulkan::MemoryUse::Readback);
        }
        if (!BData.Memory.Mapped || !BCtr.Memory.Mapped) return false;
        std::memcpy(BCtr.Memory.Mapped, &Off, 4);
        if (!::SplatPortEngine::Renderer::Vulkan::FlushMappedMemory(BCtr.Memory, 0, 4)) return false;
        Entry.Data[I] = BData;
        Entry.Counter[I] = BCtr;
        Entry.Addresses[I] = Addr;
        Entry.Sizes[I] = Size;
        Entry.Offsets[I] = Off;
        Counters[I] = BCtr.Handle;
    }
    for (unsigned I = 0; I < Entry.Count; ++I) {
        const unsigned B = (Mask & (1u << I)) ? I : First;
        Buffers[I] = Entry.Data[B].Handle;
        Ranges[I] = Entry.Data[B].Size;
    }

    vkCmdBindTransformFeedbackBuffersEXT(Cb, 0, Entry.Count, Buffers.data(), ZeroOff.data(), Ranges.data());
    vkCmdBeginTransformFeedbackEXT(Cb, 0, Entry.Count, Counters.data(), ZeroOff.data());
    if (Indices.Indexed) {
        BindIndexStream(Cb, Indices.Span.BufferHandle, Indices.Span.Offset, Indices.Type);
        vkCmdDrawIndexed(Cb, Indices.Count, Instances, 0, int32_t(FirstVertex), 0);
    } else {
        vkCmdDraw(Cb, Vertices, Instances, FirstVertex, 0);
    }
    vkCmdEndTransformFeedbackEXT(Cb, 0, Entry.Count, Counters.data(), ZeroOff.data());
    EndRendering();

    VkMemoryBarrier2 MemBar{};
    MemBar.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    MemBar.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT;
    MemBar.srcAccessMask =
        VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT;
    MemBar.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    MemBar.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.memoryBarrierCount = 1;
    Dep.pMemoryBarriers = &MemBar;
    vkCmdPipelineBarrier2(Cb, &Dep);

    for (unsigned I = 0; I < Entry.Count; ++I) {
        if (Mask & (1u << I)) {
            const uint32_t Exp = Entry.Offsets[I] + uint32_t(Assembled * Instances * Entry.Info->StreamoutStrides[I]);
            S.Regs[0xA2B7u + I * 4u] = Entry.Expected[I] = std::min(Exp, Entry.Sizes[I]);
        }
    }
    ++StreamOutDetail::PendingCount;
    if (StreamOutDetail::PendingCount >= StreamOutDetail::MaxBatch) FlushStreamouts(Mem);
    return true;
}

void ShutdownStreamouts() {
    StreamOutDetail::PendingCount = 0;
    for (auto& Row : StreamOutDetail::PoolData) {
        for (auto& B : Row) ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(B);
    }
    for (auto& Row : StreamOutDetail::PoolCounter) {
        for (auto& B : Row) ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(B);
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void FlushPendingStreamouts(uint8_t* Mem) {
    if (Internal::HasPendingStreamouts()) Internal::FlushStreamouts(Mem);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
