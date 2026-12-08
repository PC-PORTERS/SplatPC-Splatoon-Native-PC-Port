#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

struct ImageDesc {
    VkImageType Type{VK_IMAGE_TYPE_2D};
    VkFormat Format{VK_FORMAT_R8G8B8A8_UNORM};
    uint32_t Width{1};
    uint32_t Height{1};
    uint32_t Depth{1};
    uint32_t Levels{1};
    uint32_t Layers{1};
    VkImageUsageFlags Usage{0};
    VkImageCreateFlags Flags{0};
};

struct Image {
    VkImage Handle{VK_NULL_HANDLE};
    Allocation Memory{};
    ImageDesc Desc{};
    VkImageAspectFlags Aspect{VK_IMAGE_ASPECT_COLOR_BIT};
    uint64_t ImageSerial{0};
    uint64_t ContentGeneration{0};
    VkPipelineStageFlags2 PendingWriteStage{0};
    VkAccessFlags2 PendingWriteAccess{0};
    VkPipelineStageFlags2 SyncedReadStages{0};
    VkAccessFlags2 SyncedReadAccess{0};
    VkPipelineStageFlags2 UnsyncedReadStages{0};
    bool InPendingWriteList{false};
    std::vector<std::pair<uint64_t, VkImageView>> Views;

    explicit operator bool() const { return Handle != VK_NULL_HANDLE; }
};

struct ImageViewDesc {
    VkImageViewType Type{VK_IMAGE_VIEW_TYPE_2D};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    VkComponentMapping Swizzle{};
    uint32_t BaseLevel{0};
    uint32_t Levels{1};
    uint32_t BaseLayer{0};
    uint32_t Layers{1};
    VkImageAspectFlags Aspect{0};
};

VkImageAspectFlags FormatAspect(VkFormat Format);
bool FormatIsDepth(VkFormat Format);
bool FormatHasStencil(VkFormat Format);
bool FormatIsInteger(VkFormat Format);
bool FormatIsCompressed(VkFormat Format);
bool FormatSupports(VkFormat Format, VkFormatFeatureFlags Features, bool Optimal = true);
uint32_t FormatBlockBytes(VkFormat Format, VkImageAspectFlags Aspect);

bool CreateImage(Image& Img, const ImageDesc& Desc);
void DestroyImage(Image& Img);
void NoteImageGpuWrite(Image& Img);
void NoteImageTransferWrite(Image& Img);
uint64_t GetImageWriteGeneration();
VkImageView GetImageView(Image& Img, const ImageViewDesc& Desc);
uint64_t GetLiveImageCount();

VkSampler GetSampler(const VkSamplerCreateInfo& Info, const VkClearColorValue* CustomBorder = nullptr);
bool ReadImageSubresource(Image& Img, VkImageAspectFlags Aspect, uint32_t Level, uint32_t Layer, uint32_t Width,
                          uint32_t Height, std::vector<uint8_t>& OutBytes);

} // namespace SplatPortEngine::Renderer::Vulkan
