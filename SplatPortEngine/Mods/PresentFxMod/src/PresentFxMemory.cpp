#include "PresentFxPipeline.hpp"

namespace SplatPortEngine::Mods::PresentFx {

static uint32_t FindMemoryType(VkPhysicalDevice PhysicalDevice, uint32_t TypeBits, VkMemoryPropertyFlags Props) {
    VkPhysicalDeviceMemoryProperties MemProps{};
    vkGetPhysicalDeviceMemoryProperties(PhysicalDevice, &MemProps);
    for (uint32_t I = 0u; I < MemProps.memoryTypeCount; ++I) {
        if ((TypeBits & (1u << I)) && (MemProps.memoryTypes[I].propertyFlags & Props) == Props) {
            return I;
        }
    }
    return UINT32_MAX;
}

bool EnsureFxImage(VkDevice Device, VkPhysicalDevice PhysicalDevice, FxImage& Img, uint32_t Width, uint32_t Height) {
    if (Device == VK_NULL_HANDLE || PhysicalDevice == VK_NULL_HANDLE || Width == 0u || Height == 0u) return false;
    if (Img.Handle != VK_NULL_HANDLE && Img.Width == Width && Img.Height == Height) return true;

    DestroyFxImage(Device, Img);

    VkImageCreateInfo Ci{};
    Ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    Ci.imageType = VK_IMAGE_TYPE_2D;
    Ci.format = VK_FORMAT_R8G8B8A8_UNORM;
    Ci.extent = {Width, Height, 1u};
    Ci.mipLevels = 1u;
    Ci.arrayLayers = 1u;
    Ci.samples = VK_SAMPLE_COUNT_1_BIT;
    Ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    Ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
               VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    Ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    Ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(Device, &Ci, nullptr, &Img.Handle) != VK_SUCCESS) {
        Img.Handle = VK_NULL_HANDLE;
        return false;
    }

    VkMemoryRequirements Req{};
    vkGetImageMemoryRequirements(Device, Img.Handle, &Req);
    const uint32_t MemType = FindMemoryType(PhysicalDevice, Req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (MemType == UINT32_MAX) {
        DestroyFxImage(Device, Img);
        return false;
    }

    VkMemoryAllocateInfo Ai{};
    Ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    Ai.allocationSize = Req.size;
    Ai.memoryTypeIndex = MemType;
    if (vkAllocateMemory(Device, &Ai, nullptr, &Img.Memory) != VK_SUCCESS) {
        Img.Memory = VK_NULL_HANDLE;
        DestroyFxImage(Device, Img);
        return false;
    }
    if (vkBindImageMemory(Device, Img.Handle, Img.Memory, 0u) != VK_SUCCESS) {
        DestroyFxImage(Device, Img);
        return false;
    }

    VkImageViewCreateInfo Vi{};
    Vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    Vi.image = Img.Handle;
    Vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    Vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    Vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
    if (vkCreateImageView(Device, &Vi, nullptr, &Img.View) != VK_SUCCESS) {
        Img.View = VK_NULL_HANDLE;
        DestroyFxImage(Device, Img);
        return false;
    }

    Img.Width = Width;
    Img.Height = Height;
    Img.Initialized = false;
    return true;
}

void DestroyFxImage(VkDevice Device, FxImage& Img) {
    if (Device != VK_NULL_HANDLE) {
        if (Img.View != VK_NULL_HANDLE) vkDestroyImageView(Device, Img.View, nullptr);
        if (Img.Handle != VK_NULL_HANDLE) vkDestroyImage(Device, Img.Handle, nullptr);
        if (Img.Memory != VK_NULL_HANDLE) vkFreeMemory(Device, Img.Memory, nullptr);
    }
    Img = {};
}

} // namespace SplatPortEngine::Mods::PresentFx
