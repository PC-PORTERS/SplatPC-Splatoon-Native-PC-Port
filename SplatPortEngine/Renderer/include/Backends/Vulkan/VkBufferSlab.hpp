#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Vulkan {

struct SlabAlloc {
    uint32_t SlabIndex{UINT32_MAX};
    uint32_t Generation{0};
    VkBuffer Buffer{VK_NULL_HANDLE};
    VkDeviceSize Offset{0};
    VkDeviceSize AlignedSize{0};
    Allocation DedicatedMemory{};

    explicit operator bool() const { return Buffer != VK_NULL_HANDLE; }
};

SlabAlloc AllocateBufferSlab(const void* Data, VkDeviceSize CopySize, VkDeviceSize StorageSize,
                             VkDeviceSize Alignment = 16u);
void FreeBufferSlab(SlabAlloc& Alloc, uint64_t LastUsedSerial);

uint32_t GetBufferSlabCount();
uint64_t GetBufferSlabAllocatedBytes();

} // namespace SplatPortEngine::Renderer::Vulkan
