#pragma once

#define VK_NO_PROTOTYPES
#include "SplatModApi.hpp"
#include <volk.h>

#include <cstddef>
#include <cstdint>

namespace SplatPortEngine::Mods::Atmosphere {

struct VkImageResource {
    VkImage Handle{VK_NULL_HANDLE};
    VkDeviceMemory Memory{VK_NULL_HANDLE};
    VkImageView View{VK_NULL_HANDLE};
    VkImageType Type{VK_IMAGE_TYPE_2D};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    VkImageAspectFlags Aspect{VK_IMAGE_ASPECT_COLOR_BIT};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Depth{1};
    bool LayoutReady{false};
};

struct VkUploadSpan {
    VkBuffer Buffer{VK_NULL_HANDLE};
    VkDeviceSize Offset{0};
    void* Data{nullptr};
};

struct VkUploadRing {
    static constexpr uint32_t SlotCount = 4u;
    VkBuffer Buffers[SlotCount]{};
    VkDeviceMemory Memories[SlotCount]{};
    uint8_t* Mapped[SlotCount]{};
    VkDeviceSize Capacity{0};
    VkDeviceSize Cursor{0};
    uint32_t Slot{0};
};

bool InitVulkanLoader(const SplatModVulkanContext& Context);
void ShutdownVulkanLoader();
VkDevice GetVkDevice();
VkPhysicalDevice GetVkPhysicalDevice();
VkDeviceSize GetMinUboAlignment();
bool FormatSupports(VkFormat Format, VkFormatFeatureFlags Features);

bool CreateImageResource(VkImageResource& Image, VkImageType Type, VkFormat Format, uint32_t Width, uint32_t Height,
                         uint32_t Depth, VkImageUsageFlags Usage,
                         VkImageAspectFlags Aspect = VK_IMAGE_ASPECT_COLOR_BIT);
void DestroyImageResource(VkImageResource& Image);
void EnsureImageGeneralLayout(VkCommandBuffer Cmd, VkImageResource& Image);

VkSampler CreateSamplerResource(VkFilter Filter, VkSamplerAddressMode AddressU, VkSamplerAddressMode AddressV);

void BeginUploadFrame(VkUploadRing& Ring);
VkUploadSpan AllocateUploadSpan(VkUploadRing& Ring, VkDeviceSize Size, VkDeviceSize Alignment);
void DestroyUploadRing(VkUploadRing& Ring);

void CmdMemoryBarrier(VkCommandBuffer Cmd, VkAccessFlags SrcAccess, VkAccessFlags DstAccess,
                      VkPipelineStageFlags SrcStage, VkPipelineStageFlags DstStage);
inline void CmdMemoryBarrierCompute(VkCommandBuffer Cmd) {
    CmdMemoryBarrier(Cmd, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
}
inline void CmdMemoryBarrierFull(VkCommandBuffer Cmd) {
    CmdMemoryBarrier(Cmd, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                     VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
}
void CmdImageBarrier(VkCommandBuffer Cmd, VkImage Image, VkImageAspectFlags Aspect, VkImageLayout OldLayout,
                     VkImageLayout NewLayout, VkAccessFlags SrcAccess, VkAccessFlags DstAccess,
                     VkPipelineStageFlags SrcStage, VkPipelineStageFlags DstStage);

} // namespace SplatPortEngine::Mods::Atmosphere
