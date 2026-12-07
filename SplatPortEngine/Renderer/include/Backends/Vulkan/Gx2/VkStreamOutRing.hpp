#pragma once

#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::StreamOutDetail {

inline constexpr size_t MaxBatch = 64u;
inline constexpr VkDeviceSize RingGuardBytes = 1024u;
inline constexpr VkDeviceSize XfbRingBytes = 16ull << 20;
inline constexpr VkDeviceSize CounterStride = 64u;

struct BatchEntry {
    std::array<VkDeviceSize, 4> RingOffset{};
    std::array<VkDeviceSize, 4> RingBytes{};
    std::array<::SplatPortEngine::Renderer::Vulkan::Buffer, 4> Oversize{};
    std::array<uint32_t, 4> Addresses{};
    std::array<uint32_t, 4> Sizes{};
    std::array<uint32_t, 4> Offsets{};
    std::array<uint32_t, 4> Expected{};
    std::array<uint64_t, 4> MemHashes{};
    uint64_t SubmitSerial{0};
    uint32_t Mask{0};
    uint32_t Count{0};
    const R700TranslationInfo* Info{nullptr};
    bool Active{false};
};

inline uint64_t HashStreamoutGuestBytes(const uint8_t* Data, uint32_t Size) noexcept {
    uint64_t H = 0xCBF29CE484222325ull ^ Size;
    uint32_t I = 0u;
    for (; I + 8u <= Size; I += 8u) {
        uint64_t W = 0u;
        std::memcpy(&W, Data + I, 8u);
        H ^= W;
        H *= 0x9E3779B97F4A7C15ull;
        H ^= H >> 33;
    }
    for (; I < Size; ++I) {
        H ^= Data[I];
        H *= 0x100000001B3ull;
    }
    return H;
}

struct StreamOutRingState {
    std::array<BatchEntry, MaxBatch> Entries{};
    ::SplatPortEngine::Renderer::Vulkan::Buffer XfbRing{};
    ::SplatPortEngine::Renderer::Vulkan::Buffer CounterRing{};
    ::SplatPortEngine::Renderer::Vulkan::Buffer ReadbackScratch{};
    VkDeviceSize XfbCursor{RingGuardBytes};
    size_t ActiveCount{0};
    size_t NextSlot{0};
    uint8_t* LastMem{nullptr};
    VkPhysicalDeviceTransformFeedbackPropertiesEXT TfLimits{};
    bool TfLimitsValid{false};
};

inline StreamOutRingState& RingState() {
    static StreamOutRingState S;
    return S;
}

inline void RetireEntry(BatchEntry& E) {
    if (!E.Active) return;
    for (auto& B : E.Oversize) ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(B);
    E.Active = false;
    auto& R = RingState();
    if (R.ActiveCount > 0u) --R.ActiveCount;
}

inline void RetireBySerial(uint64_t Serial) {
    auto& R = RingState();
    for (auto& E : R.Entries) {
        if (E.Active && E.SubmitSerial <= Serial) RetireEntry(E);
    }
}

inline bool RangeOverlapsActive(VkDeviceSize Begin, VkDeviceSize End) {
    const auto& R = RingState();
    for (const auto& E : R.Entries) {
        if (!E.Active) continue;
        for (unsigned I = 0u; I < E.Count; ++I) {
            if ((E.Mask & (1u << I)) && E.RingBytes[I] && E.RingOffset[I] < End &&
                E.RingOffset[I] + E.RingBytes[I] > Begin) {
                return true;
            }
        }
    }
    return false;
}

inline bool EnsureRings() {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    auto& R = RingState();
    if (!R.XfbRing.Handle) {
        R.XfbRing = Vk::CreateBuffer(
            XfbRingBytes, VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            Vk::MemoryUse::DeviceLocalMapped);
        R.XfbCursor = RingGuardBytes;
    }
    if (!R.CounterRing.Handle) {
        R.CounterRing =
            Vk::CreateBuffer(VkDeviceSize(MaxBatch) * 4u * CounterStride,
                             VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT_EXT, Vk::MemoryUse::Readback);
    }
    if (!R.TfLimitsValid) {
        R.TfLimits.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT;
        VkPhysicalDeviceProperties2 Props{};
        Props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        Props.pNext = &R.TfLimits;
        vkGetPhysicalDeviceProperties2(Vk::GetPhysicalDevice(), &Props);
        R.TfLimitsValid = true;
    }
    return R.XfbRing.Handle != VK_NULL_HANDLE && R.CounterRing.Handle != VK_NULL_HANDLE &&
           R.CounterRing.Memory.Mapped != nullptr;
}

inline VkDeviceSize PrepareReadbackScratch(std::array<std::array<VkDeviceSize, 4>, MaxBatch>& ScratchOffsets) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    auto& R = RingState();
    VkDeviceSize ScratchTotal = 0u;
    for (size_t Idx = 0u; Idx < MaxBatch; ++Idx) {
        const auto& E = R.Entries[Idx];
        if (!E.Active) continue;
        for (unsigned I = 0u; I < E.Count; ++I) {
            if (!(E.Mask & (1u << I)) || E.Oversize[I].Handle || !E.Sizes[I]) continue;
            ScratchOffsets[Idx][I] = ScratchTotal;
            ScratchTotal += (VkDeviceSize(E.Sizes[I]) + 15u) & ~VkDeviceSize(15u);
        }
    }
    if (ScratchTotal == 0u) return 0u;
    if (R.ReadbackScratch.Size < ScratchTotal) {
        Vk::DestroyBuffer(R.ReadbackScratch);
        R.ReadbackScratch = Vk::CreateBuffer(ScratchTotal, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Vk::MemoryUse::Readback);
    }
    if (R.ReadbackScratch.Memory.Mapped) {
        VkCommandBuffer Cb = Vk::GetCommandBuffer();
        for (size_t Idx = 0u; Idx < MaxBatch; ++Idx) {
            const auto& E = R.Entries[Idx];
            if (!E.Active) continue;
            for (unsigned I = 0u; I < E.Count; ++I) {
                if (!(E.Mask & (1u << I)) || E.Oversize[I].Handle || !E.Sizes[I]) continue;
                const VkBufferCopy Copy{E.RingOffset[I], ScratchOffsets[Idx][I], E.Sizes[I]};
                vkCmdCopyBuffer(Cb, R.XfbRing.Handle, R.ReadbackScratch.Handle, 1u, &Copy);
            }
        }
    }
    return ScratchTotal;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::StreamOutDetail
