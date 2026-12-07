#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkImages.hpp"

#include <algorithm>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

struct ImageCountersState {
    uint64_t ImageGeneration{0};
    uint64_t ImageSerial{0};
    uint64_t LiveImages{0};
};

ImageCountersState& GetImageCounters() {
    static ImageCountersState State;
    return State;
}

void ResetImageCounters() {
    GetImageCounters().LiveImages = 0u;
}

} // namespace Detail

bool CreateImage(Image& Img, const ImageDesc& Desc) {
    const VkDevice Device = GetDevice();
    VkImageCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    Info.flags = Desc.Flags;
    Info.imageType = Desc.Type;
    Info.format = Desc.Format;
    Info.extent = {std::max(1u, Desc.Width), std::max(1u, Desc.Height),
                   Desc.Type == VK_IMAGE_TYPE_3D ? std::max(1u, Desc.Depth) : 1u};
    Info.mipLevels = std::max(1u, Desc.Levels);
    Info.arrayLayers = Desc.Type == VK_IMAGE_TYPE_3D ? 1u : std::max(1u, Desc.Layers);
    Info.samples = VK_SAMPLE_COUNT_1_BIT;
    Info.tiling = VK_IMAGE_TILING_OPTIMAL;
    Info.usage = Desc.Usage;
    if (GetCaps().AttachmentFeedbackLoopLayout &&
        (Desc.Usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)) != 0u &&
        (Desc.Usage & VK_IMAGE_USAGE_SAMPLED_BIT) != 0u) {
        Info.usage |= VK_IMAGE_USAGE_ATTACHMENT_FEEDBACK_LOOP_BIT_EXT;
    }
    Info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    Info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    if (vkCreateImage(Device, &Info, nullptr, &Img.Handle) != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Error, "vk", "vkCreateImage failed (format %d %ux%ux%u)",
                        static_cast<int>(Desc.Format), Desc.Width, Desc.Height, Desc.Depth);
        Img.Handle = VK_NULL_HANDLE;
        return false;
    }

    VkMemoryDedicatedRequirements Dedicated{};
    Dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS;
    VkMemoryRequirements2 Req{};
    Req.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
    Req.pNext = &Dedicated;
    VkImageMemoryRequirementsInfo2 Query{};
    Query.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2;
    Query.image = Img.Handle;
    vkGetImageMemoryRequirements2(Device, &Query, &Req);

    VkMemoryDedicatedAllocateInfo DedInfo{};
    DedInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    DedInfo.image = Img.Handle;
    const bool UseDedicated = Dedicated.requiresDedicatedAllocation || Dedicated.prefersDedicatedAllocation;
    Img.Memory =
        AllocateMemory(Req.memoryRequirements, MemoryUse::DeviceLocal, false, UseDedicated ? &DedInfo : nullptr);
    if (!Img.Memory || vkBindImageMemory(Device, Img.Handle, Img.Memory.Memory, Img.Memory.Offset) != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "Out of device memory for %ux%u image", Desc.Width, Desc.Height);
        vkDestroyImage(Device, Img.Handle, nullptr);
        Img.Handle = VK_NULL_HANDLE;
        FreeMemoryNow(Img.Memory);
        return false;
    }

    auto& S = Detail::GetImageCounters();
    Img.Desc = Desc;
    Img.Desc.Usage = Info.usage;
    Img.Desc.Levels = Info.mipLevels;
    Img.Desc.Layers = Info.arrayLayers;
    Img.Aspect = FormatAspect(Desc.Format);
    Img.ImageSerial = ++S.ImageSerial;
    Img.ContentGeneration = ++S.ImageGeneration;
    Img.Views.clear();

    VkImageMemoryBarrier2 Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    Barrier.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
    Barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    Barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    Barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    Barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    Barrier.srcQueueFamilyIndex = Barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    Barrier.image = Img.Handle;
    Barrier.subresourceRange = {Img.Aspect, 0u, VK_REMAINING_MIP_LEVELS, 0u, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.imageMemoryBarrierCount = 1u;
    Dep.pImageMemoryBarriers = &Barrier;
    vkCmdPipelineBarrier2(GetPrologueCommandBuffer(), &Dep);
    ++S.LiveImages;
    return true;
}

void DestroyImage(Image& Img) {
    if (Img.Handle == VK_NULL_HANDLE) return;
    UntrackImageHazards(Img);
    const VkImage Handle = Img.Handle;
    Allocation Mem = Img.Memory;
    std::vector<VkImageView> Views;
    Views.reserve(Img.Views.size());
    for (const auto& Entry : Img.Views) Views.push_back(Entry.second);

    Img.Handle = VK_NULL_HANDLE;
    Img.ImageSerial = 0u;
    Img.Views.clear();
    Img.Memory = {};
    --Detail::GetImageCounters().LiveImages;

    DeferCleanup([Handle, Mem, Views]() mutable {
        const VkDevice Device = GetDevice();
        for (VkImageView V : Views) vkDestroyImageView(Device, V, nullptr);
        vkDestroyImage(Device, Handle, nullptr);
        FreeMemoryNow(Mem);
    });
}

void NoteImageGpuWrite(Image& Img) {
    Img.ContentGeneration = ++Detail::GetImageCounters().ImageGeneration;
    NoteImageWriteStage(Img, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_MEMORY_WRITE_BIT, false);
}

void NoteImageTransferWrite(Image& Img) {
    Img.ContentGeneration = ++Detail::GetImageCounters().ImageGeneration;
    NoteImageWriteStage(Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
}

uint64_t GetImageWriteGeneration() {
    return Detail::GetImageCounters().ImageGeneration;
}

VkImageView GetImageView(Image& Img, const ImageViewDesc& Desc) {
    const VkFormat Format = Desc.Format == VK_FORMAT_UNDEFINED ? Img.Desc.Format : Desc.Format;
    VkImageAspectFlags Aspect = Desc.Aspect != 0u ? Desc.Aspect : Img.Aspect;
    if (Desc.Aspect == 0u && (Aspect & VK_IMAGE_ASPECT_DEPTH_BIT) != 0u) Aspect = VK_IMAGE_ASPECT_DEPTH_BIT;

    uint64_t Key = uint64_t(Format) | (uint64_t(Desc.Type) << 24) | (uint64_t(Aspect) << 28);
    Key = Key * 1000003u ^ (uint64_t(Desc.BaseLevel) | (uint64_t(Desc.Levels) << 8) | (uint64_t(Desc.BaseLayer) << 16) |
                            (uint64_t(Desc.Layers) << 40));
    Key = Key * 1000003u ^ (uint64_t(Desc.Swizzle.r) | (uint64_t(Desc.Swizzle.g) << 8) |
                            (uint64_t(Desc.Swizzle.b) << 16) | (uint64_t(Desc.Swizzle.a) << 24));
    for (const auto& Entry : Img.Views) {
        if (Entry.first == Key) return Entry.second;
    }

    VkImageViewCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    Info.image = Img.Handle;
    Info.viewType = Desc.Type;
    Info.format = Format;
    Info.components = Desc.Swizzle;
    Info.subresourceRange = {Aspect, Desc.BaseLevel, std::max(1u, Desc.Levels), Desc.BaseLayer,
                             std::max(1u, Desc.Layers)};

    VkImageViewUsageCreateInfo Usage{};
    Usage.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO;
    if (Format != Img.Desc.Format) {
        auto& DevState = Detail::GetDeviceState();
        auto [PropIt, Inserted] = DevState.FormatProps.try_emplace(Format);
        if (Inserted) vkGetPhysicalDeviceFormatProperties(GetPhysicalDevice(), Format, &PropIt->second);
        const auto F = PropIt->second.optimalTilingFeatures;
        VkImageUsageFlags Allowed = 0u;
        if (F & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) Allowed |= VK_IMAGE_USAGE_SAMPLED_BIT;
        if (F & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) Allowed |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (F & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) Allowed |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (F & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) Allowed |= VK_IMAGE_USAGE_STORAGE_BIT;
        if ((Allowed & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)) != 0u &&
            (Allowed & VK_IMAGE_USAGE_SAMPLED_BIT) != 0u) {
            Allowed |= VK_IMAGE_USAGE_ATTACHMENT_FEEDBACK_LOOP_BIT_EXT;
        }
        Usage.usage = Img.Desc.Usage & Allowed;
        if (Usage.usage != 0u) Info.pNext = &Usage;
    }

    VkImageView View = VK_NULL_HANDLE;
    if (vkCreateImageView(GetDevice(), &Info, nullptr, &View) != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Error, "vk", "vkCreateImageView failed (format %d)", static_cast<int>(Format));
        return VK_NULL_HANDLE;
    }
    Img.Views.emplace_back(Key, View);
    return View;
}

uint64_t GetLiveImageCount() {
    return Detail::GetImageCounters().LiveImages;
}

} // namespace SplatPortEngine::Renderer::Vulkan
