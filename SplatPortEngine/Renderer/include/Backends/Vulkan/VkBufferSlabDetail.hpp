#pragma once

#include "Backends/Vulkan/VkBufferSlab.hpp"

#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::SlabDetail {

inline constexpr VkDeviceSize SlabSize = 16ull << 20;
inline constexpr VkDeviceSize MaxSuballocSize = 8ull << 20;
inline constexpr VkBufferUsageFlags SlabUsage =
    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;

struct FreeRange {
    VkDeviceSize Offset{0};
    VkDeviceSize Size{0};
};

struct BufferSlab {
    Buffer Buf{};
    uint32_t Generation{1};
    std::vector<FreeRange> Free;
};

struct SlabManagerState {
    std::vector<BufferSlab> Slabs;
    uint64_t Epoch{1};
    uint64_t TotalAllocatedBytes{0};
};

SlabManagerState& GetSlabState();
void CoalesceFreeRange(std::vector<FreeRange>& Free, VkDeviceSize Offset, VkDeviceSize Size);
void ReturnRangeNow(uint64_t Epoch, uint32_t Index, uint32_t Gen, VkDeviceSize Offset, VkDeviceSize Size);

} // namespace SplatPortEngine::Renderer::Vulkan::SlabDetail
