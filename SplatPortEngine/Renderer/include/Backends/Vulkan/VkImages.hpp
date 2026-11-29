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

bool CreateImage(Image& Img, const ImageDesc& Desc);
void DestroyImage(Image& Img);
void NoteImageGpuWrite(Image& Img);
VkImageView GetImageView(Image& Img, const ImageViewDesc& Desc);
uint64_t GetLiveImageCount();

} // namespace SplatPortEngine::Renderer::Vulkan
