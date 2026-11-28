#include "VkResources.hpp"
#include "Log.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Mods::Atmosphere {

static VkInstance CachedInstance{VK_NULL_HANDLE};
static VkPhysicalDevice CachedPhysicalDevice{VK_NULL_HANDLE};
static VkDevice CachedDevice{VK_NULL_HANDLE};
static VkPhysicalDeviceMemoryProperties CachedMemProps{};
static VkPhysicalDeviceProperties CachedDeviceProps{};

bool InitVulkanLoader(const SplatModVulkanContext& Context) {
    if (!Context.instance || !Context.physical_device || !Context.device) return false;
    if (volkInitialize() != VK_SUCCESS) {
        LogError("weather", "volkInitialize failed");
        return false;
    }
    CachedInstance = reinterpret_cast<VkInstance>(Context.instance);
    CachedPhysicalDevice = reinterpret_cast<VkPhysicalDevice>(Context.physical_device);
    CachedDevice = reinterpret_cast<VkDevice>(Context.device);
    volkLoadInstance(CachedInstance);
    volkLoadDevice(CachedDevice);
    vkGetPhysicalDeviceMemoryProperties(CachedPhysicalDevice, &CachedMemProps);
    vkGetPhysicalDeviceProperties(CachedPhysicalDevice, &CachedDeviceProps);
    return true;
}

void ShutdownVulkanLoader() {
    CachedInstance = VK_NULL_HANDLE;
    CachedPhysicalDevice = VK_NULL_HANDLE;
    CachedDevice = VK_NULL_HANDLE;
}

VkDevice GetVkDevice() {
    return CachedDevice;
}
VkPhysicalDevice GetVkPhysicalDevice() {
    return CachedPhysicalDevice;
}
VkDeviceSize GetMinUboAlignment() {
    return std::max<VkDeviceSize>(16u, CachedDeviceProps.limits.minUniformBufferOffsetAlignment);
}

bool FormatSupports(VkFormat Format, VkFormatFeatureFlags Features) {
    if (!CachedPhysicalDevice) return false;
    VkFormatProperties Props{};
    vkGetPhysicalDeviceFormatProperties(CachedPhysicalDevice, Format, &Props);
    return (Props.optimalTilingFeatures & Features) == Features;
}

static uint32_t FindMemoryType(uint32_t TypeBits, VkMemoryPropertyFlags Required) {
    for (uint32_t Index = 0; Index < CachedMemProps.memoryTypeCount; ++Index) {
        if ((TypeBits & (1u << Index)) && (CachedMemProps.memoryTypes[Index].propertyFlags & Required) == Required) {
            return Index;
        }
    }
    return UINT32_MAX;
}

bool CreateImageResource(VkImageResource& Image, VkImageType Type, VkFormat Format, uint32_t Width, uint32_t Height,
                         uint32_t Depth, VkImageUsageFlags Usage, VkImageAspectFlags Aspect) {
    if (Image.Handle != VK_NULL_HANDLE && Image.Type == Type && Image.Format == Format && Image.Width == Width &&
        Image.Height == Height && Image.Depth == Depth) {
        return true;
    }
    DestroyImageResource(Image);
    if (!CachedDevice) return false;

    VkImageCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    Info.imageType = Type;
    Info.format = Format;
    Info.extent = {std::max(1u, Width), std::max(1u, Height), Type == VK_IMAGE_TYPE_3D ? std::max(1u, Depth) : 1u};
    Info.mipLevels = 1u;
    Info.arrayLayers = 1u;
    Info.samples = VK_SAMPLE_COUNT_1_BIT;
    Info.tiling = VK_IMAGE_TILING_OPTIMAL;
    Info.usage = Usage;
    Info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    Info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    if (vkCreateImage(CachedDevice, &Info, nullptr, &Image.Handle) != VK_SUCCESS) return false;

    VkMemoryRequirements Req{};
    vkGetImageMemoryRequirements(CachedDevice, Image.Handle, &Req);
    const uint32_t MemType = FindMemoryType(Req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (MemType == UINT32_MAX) {
        DestroyImageResource(Image);
        return false;
    }

    VkMemoryAllocateInfo Alloc{};
    Alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    Alloc.allocationSize = Req.size;
    Alloc.memoryTypeIndex = MemType;
    if (vkAllocateMemory(CachedDevice, &Alloc, nullptr, &Image.Memory) != VK_SUCCESS ||
        vkBindImageMemory(CachedDevice, Image.Handle, Image.Memory, 0u) != VK_SUCCESS) {
        DestroyImageResource(Image);
        return false;
    }

    VkImageViewCreateInfo ViewInfo{};
    ViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    ViewInfo.image = Image.Handle;
    ViewInfo.viewType = (Type == VK_IMAGE_TYPE_3D) ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
    ViewInfo.format = Format;
    ViewInfo.subresourceRange = {Aspect, 0u, 1u, 0u, 1u};
    if (vkCreateImageView(CachedDevice, &ViewInfo, nullptr, &Image.View) != VK_SUCCESS) {
        DestroyImageResource(Image);
        return false;
    }

    Image.Type = Type;
    Image.Format = Format;
    Image.Aspect = Aspect;
    Image.Width = Info.extent.width;
    Image.Height = Info.extent.height;
    Image.Depth = Info.extent.depth;
    Image.LayoutReady = false;
    return true;
}

void DestroyImageResource(VkImageResource& Image) {
    if (!CachedDevice) {
        Image = {};
        return;
    }
    if (Image.View != VK_NULL_HANDLE) vkDestroyImageView(CachedDevice, Image.View, nullptr);
    if (Image.Handle != VK_NULL_HANDLE) vkDestroyImage(CachedDevice, Image.Handle, nullptr);
    if (Image.Memory != VK_NULL_HANDLE) vkFreeMemory(CachedDevice, Image.Memory, nullptr);
    Image = {};
}

void EnsureImageGeneralLayout(VkCommandBuffer Cmd, VkImageResource& Image) {
    if (Image.Handle == VK_NULL_HANDLE || Image.LayoutReady) return;
    CmdImageBarrier(Cmd, Image.Handle, Image.Aspect, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0u,
                    VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    Image.LayoutReady = true;
}

VkSampler CreateSamplerResource(VkFilter Filter, VkSamplerAddressMode AddressU, VkSamplerAddressMode AddressV) {
    if (!CachedDevice) return VK_NULL_HANDLE;
    VkSamplerCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    Info.magFilter = Info.minFilter = Filter;
    Info.addressModeU = AddressU;
    Info.addressModeV = AddressV;
    Info.addressModeW = AddressU;
    Info.maxLod = 1.0f;
    VkSampler Sampler = VK_NULL_HANDLE;
    vkCreateSampler(CachedDevice, &Info, nullptr, &Sampler);
    return Sampler;
}

void BeginUploadFrame(VkUploadRing& Ring) {
    Ring.Slot = (Ring.Slot + 1u) % VkUploadRing::SlotCount;
    Ring.Cursor = 0u;
}

VkUploadSpan AllocateUploadSpan(VkUploadRing& Ring, VkDeviceSize Size, VkDeviceSize Alignment) {
    if (!CachedDevice || Size == 0u) return {};
    constexpr VkDeviceSize DefaultCapacity = 8u * 1024u * 1024u;
    if (Ring.Capacity < std::max(DefaultCapacity, Size)) {
        DestroyUploadRing(Ring);
        Ring.Capacity = std::max(DefaultCapacity, Size * 2u);
        for (uint32_t I = 0; I < VkUploadRing::SlotCount; ++I) {
            VkBufferCreateInfo BufInfo{};
            BufInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            BufInfo.size = Ring.Capacity;
            BufInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            BufInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (vkCreateBuffer(CachedDevice, &BufInfo, nullptr, &Ring.Buffers[I]) != VK_SUCCESS) {
                DestroyUploadRing(Ring);
                return {};
            }
            VkMemoryRequirements Req{};
            vkGetBufferMemoryRequirements(CachedDevice, Ring.Buffers[I], &Req);
            const uint32_t MemType = FindMemoryType(Req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                                            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            if (MemType == UINT32_MAX) {
                DestroyUploadRing(Ring);
                return {};
            }
            VkMemoryAllocateInfo Alloc{};
            Alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            Alloc.allocationSize = Req.size;
            Alloc.memoryTypeIndex = MemType;
            void* Ptr = nullptr;
            if (vkAllocateMemory(CachedDevice, &Alloc, nullptr, &Ring.Memories[I]) != VK_SUCCESS ||
                vkBindBufferMemory(CachedDevice, Ring.Buffers[I], Ring.Memories[I], 0u) != VK_SUCCESS ||
                vkMapMemory(CachedDevice, Ring.Memories[I], 0u, Ring.Capacity, 0u, &Ptr) != VK_SUCCESS) {
                DestroyUploadRing(Ring);
                return {};
            }
            Ring.Mapped[I] = static_cast<uint8_t*>(Ptr);
        }
    }

    const VkDeviceSize Align = std::max<VkDeviceSize>(16u, Alignment);
    const VkDeviceSize AlignedOffset = (Ring.Cursor + Align - 1u) & ~(Align - 1u);
    if (AlignedOffset + Size > Ring.Capacity) return {};
    Ring.Cursor = AlignedOffset + Size;
    return {Ring.Buffers[Ring.Slot], AlignedOffset, Ring.Mapped[Ring.Slot] + AlignedOffset};
}

void DestroyUploadRing(VkUploadRing& Ring) {
    if (!CachedDevice) {
        Ring = {};
        return;
    }
    for (uint32_t I = 0; I < VkUploadRing::SlotCount; ++I) {
        if (Ring.Mapped[I]) vkUnmapMemory(CachedDevice, Ring.Memories[I]);
        if (Ring.Buffers[I] != VK_NULL_HANDLE) vkDestroyBuffer(CachedDevice, Ring.Buffers[I], nullptr);
        if (Ring.Memories[I] != VK_NULL_HANDLE) vkFreeMemory(CachedDevice, Ring.Memories[I], nullptr);
    }
    Ring = {};
}

void CmdMemoryBarrierFull(VkCommandBuffer Cmd) {
    VkMemoryBarrier Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    Barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    Barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(Cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0u, 1u, &Barrier,
                         0u, nullptr, 0u, nullptr);
}

void CmdImageBarrier(VkCommandBuffer Cmd, VkImage Image, VkImageAspectFlags Aspect, VkImageLayout OldLayout,
                     VkImageLayout NewLayout, VkAccessFlags SrcAccess, VkAccessFlags DstAccess,
                     VkPipelineStageFlags SrcStage, VkPipelineStageFlags DstStage) {
    VkImageMemoryBarrier Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    Barrier.srcAccessMask = SrcAccess;
    Barrier.dstAccessMask = DstAccess;
    Barrier.oldLayout = OldLayout;
    Barrier.newLayout = NewLayout;
    Barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    Barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    Barrier.image = Image;
    Barrier.subresourceRange = {Aspect, 0u, 1u, 0u, 1u};
    vkCmdPipelineBarrier(Cmd, SrcStage, DstStage, 0u, 0u, nullptr, 0u, nullptr, 1u, &Barrier);
}

} // namespace SplatPortEngine::Mods::Atmosphere
