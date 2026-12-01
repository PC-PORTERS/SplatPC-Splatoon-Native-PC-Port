#include "Utils.hpp"
#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/VkImages.hpp"

#include <array>
#include <cstring>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

struct SamplerKey {
    static constexpr size_t InfoBytes = sizeof(VkSamplerCreateInfo) - offsetof(VkSamplerCreateInfo, flags);
    std::array<uint8_t, InfoBytes + sizeof(VkClearColorValue)> Bytes{};
    bool HasBorder{false};

    bool operator==(const SamplerKey& Other) const { return HasBorder == Other.HasBorder && Bytes == Other.Bytes; }
};

struct SamplerKeyHash {
    size_t operator()(const SamplerKey& Key) const noexcept {
        uint64_t H = Utils::Fnv1a64Bytes(Key.Bytes.data(), Key.Bytes.size()) ^ uint64_t(Key.HasBorder);
        H ^= H >> 29;
        return static_cast<size_t>(H);
    }
};

std::unordered_map<SamplerKey, VkSampler, SamplerKeyHash>& GetSamplerMap() {
    static std::unordered_map<SamplerKey, VkSampler, SamplerKeyHash> Map;
    return Map;
}

void ShutdownSamplerAndImageCounters(VkDevice Device) {
    auto& Map = GetSamplerMap();
    for (auto& [Key, Sampler] : Map) {
        if (Sampler != VK_NULL_HANDLE) vkDestroySampler(Device, Sampler, nullptr);
    }
    Map.clear();
}

} // namespace Detail

VkSampler GetSampler(const VkSamplerCreateInfo& Info, const VkClearColorValue* CustomBorder) {
    Detail::SamplerKey Key;
    std::memcpy(Key.Bytes.data(), &Info.flags, Detail::SamplerKey::InfoBytes);
    if (CustomBorder) {
        Key.HasBorder = true;
        std::memcpy(Key.Bytes.data() + Detail::SamplerKey::InfoBytes, CustomBorder, sizeof(VkClearColorValue));
    }
    auto& Sampler = Detail::GetSamplerMap()[Key];
    if (Sampler != VK_NULL_HANDLE) return Sampler;

    VkSamplerCreateInfo Create = Info;
    VkSamplerCustomBorderColorCreateInfoEXT Border{};
    Border.sType = VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT;
    if (CustomBorder) {
        Border.customBorderColor = *CustomBorder;
        Border.format = VK_FORMAT_UNDEFINED;
        Create.pNext = &Border;
    }
    if (vkCreateSampler(GetDevice(), &Create, nullptr, &Sampler) != VK_SUCCESS) Sampler = VK_NULL_HANDLE;
    return Sampler;
}

bool ReadImageSubresource(Image& Img, VkImageAspectFlags Aspect, uint32_t Level, uint32_t Layer, uint32_t Width,
                          uint32_t Height, std::vector<uint8_t>& OutBytes) {
    LeaveActiveRendering();
    if (Img.Handle == VK_NULL_HANDLE) return false;
    const VkFormat Format = Img.Desc.Format;
    const bool Compressed = FormatIsCompressed(Format);
    const uint32_t Bw = Compressed ? (Width + 3u) / 4u : Width;
    const uint32_t Bh = Compressed ? (Height + 3u) / 4u : Height;
    const VkDeviceSize Bytes = VkDeviceSize(Bw) * Bh * FormatBlockBytes(Format, Aspect);

    Buffer Staging = CreateBuffer(Bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemoryUse::Readback);
    if (Staging.Handle == VK_NULL_HANDLE) return false;

    VkCommandBuffer Cb = GetCommandBuffer();
    BarrierIfDirty();
    VkBufferImageCopy Region{};
    Region.imageSubresource = {Aspect, Level, Img.Desc.Type == VK_IMAGE_TYPE_3D ? 0u : Layer, 1u};
    Region.imageOffset = {0, 0, Img.Desc.Type == VK_IMAGE_TYPE_3D ? int32_t(Layer) : 0};
    Region.imageExtent = {Width, Height, 1u};
    vkCmdCopyImageToBuffer(Cb, Img.Handle, VK_IMAGE_LAYOUT_GENERAL, Staging.Handle, 1u, &Region);

    VkMemoryBarrier2 Host{};
    Host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    Host.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    Host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    Host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    Host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.memoryBarrierCount = 1u;
    Dep.pMemoryBarriers = &Host;
    vkCmdPipelineBarrier2(Cb, &Dep);

    const uint64_t Serial = SubmitCommands(false);
    const bool Ok = WaitSerial(Serial);
    if (Ok) {
        const bool Visible = InvalidateMappedMemory(Staging.Memory);
        if (Visible) OutBytes.assign(Staging.Memory.Mapped, Staging.Memory.Mapped + Bytes);
        vkDestroyBuffer(GetDevice(), Staging.Handle, nullptr);
        FreeMemoryNow(Staging.Memory);
        return Visible;
    }
    DestroyBuffer(Staging);
    return false;
}

} // namespace SplatPortEngine::Renderer::Vulkan
