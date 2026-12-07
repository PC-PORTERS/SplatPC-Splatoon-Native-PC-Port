#pragma once

#include "Backends/Vulkan/VkDevice.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Vulkan {

enum class MemoryUse { DeviceLocal, DeviceLocalMapped, Upload, Readback };

struct Allocation {
    VkDeviceMemory Memory{VK_NULL_HANDLE};
    VkDeviceSize Offset{0};
    VkDeviceSize Size{0};
    uint8_t* Mapped{nullptr};
    int32_t Block{-1};
    uint32_t Pool{0};
    uint32_t MemoryType{0};
    VkMemoryPropertyFlags Properties{0};
    VkDeviceSize BackingSize{0};

    explicit operator bool() const { return Memory != VK_NULL_HANDLE; }
};

struct Buffer {
    VkBuffer Handle{VK_NULL_HANDLE};
    Allocation Memory{};
    VkDeviceSize Size{0};
};

struct UploadSpan {
    VkBuffer BufferHandle{VK_NULL_HANDLE};
    VkDeviceSize Offset{0};
    VkDeviceSize Size{0};
    uint8_t* Data{nullptr};
    uint64_t ChunkId{0};
};

Allocation AllocateMemory(const VkMemoryRequirements& Requirements, MemoryUse Use, bool LinearResource,
                          const VkMemoryDedicatedAllocateInfo* Dedicated = nullptr);
void FreeMemoryNow(Allocation& Alloc);
const VkPhysicalDeviceMemoryProperties& GetMemoryProperties();

bool FlushMappedMemory(const Allocation& Alloc, VkDeviceSize Offset = 0u, VkDeviceSize Bytes = VK_WHOLE_SIZE);
bool InvalidateMappedMemory(const Allocation& Alloc, VkDeviceSize Offset = 0u, VkDeviceSize Bytes = VK_WHOLE_SIZE);

uint64_t GetAllocatedBytes();
void GetMemoryUsageBreakdown(uint64_t& OutDeviceLocal, uint64_t& OutHostOnly, uint64_t& OutHostVisibleLocal);

Buffer CreateBuffer(VkDeviceSize Size, VkBufferUsageFlags Usage, MemoryUse Use);
void DestroyBuffer(Buffer& Buf);

UploadSpan AllocateUpload(VkDeviceSize Bytes, VkDeviceSize Alignment);
bool IsUploadSpanResident(const UploadSpan& Span);
bool KeepUploadSpanAlive(const UploadSpan& Span);

} // namespace SplatPortEngine::Renderer::Vulkan
