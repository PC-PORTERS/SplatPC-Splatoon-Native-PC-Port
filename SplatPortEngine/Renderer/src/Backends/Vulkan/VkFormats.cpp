#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/VkImages.hpp"

namespace SplatPortEngine::Renderer::Vulkan {

bool FormatIsDepth(VkFormat Format) {
    switch (Format) {
    case VK_FORMAT_D16_UNORM:
    case VK_FORMAT_X8_D24_UNORM_PACK32:
    case VK_FORMAT_D32_SFLOAT:
    case VK_FORMAT_D16_UNORM_S8_UINT:
    case VK_FORMAT_D24_UNORM_S8_UINT:
    case VK_FORMAT_D32_SFLOAT_S8_UINT: return true;
    default: return false;
    }
}

bool FormatHasStencil(VkFormat Format) {
    return Format == VK_FORMAT_D16_UNORM_S8_UINT || Format == VK_FORMAT_D24_UNORM_S8_UINT ||
           Format == VK_FORMAT_D32_SFLOAT_S8_UINT || Format == VK_FORMAT_S8_UINT;
}

VkImageAspectFlags FormatAspect(VkFormat Format) {
    if (!FormatIsDepth(Format)) {
        return Format == VK_FORMAT_S8_UINT ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    }
    return VK_IMAGE_ASPECT_DEPTH_BIT | (FormatHasStencil(Format) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u);
}

bool FormatIsInteger(VkFormat Format) {
    switch (Format) {
    case VK_FORMAT_R8_UINT:
    case VK_FORMAT_R8G8_UINT:
    case VK_FORMAT_R8G8B8A8_UINT:
    case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R16G16_UINT:
    case VK_FORMAT_R16G16B16A16_UINT:
    case VK_FORMAT_R32_UINT:
    case VK_FORMAT_R32G32_UINT:
    case VK_FORMAT_R32G32B32A32_UINT:
    case VK_FORMAT_R8_SINT:
    case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R8G8B8A8_SINT:
    case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R16G16_SINT:
    case VK_FORMAT_R16G16B16A16_SINT:
    case VK_FORMAT_R32_SINT:
    case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R32G32B32A32_SINT:
    case VK_FORMAT_A2B10G10R10_UINT_PACK32: return true;
    default: return false;
    }
}

bool FormatIsCompressed(VkFormat Format) {
    return Format >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && Format <= VK_FORMAT_BC7_SRGB_BLOCK;
}

bool FormatSupports(VkFormat Format, VkFormatFeatureFlags Features, bool Optimal) {
    auto& S = Detail::GetDeviceState();
    auto [It, Inserted] = S.FormatProps.try_emplace(Format);
    if (Inserted) vkGetPhysicalDeviceFormatProperties(S.Physical, Format, &It->second);
    const auto& Props = It->second;
    return ((Optimal ? Props.optimalTilingFeatures : Props.linearTilingFeatures) & Features) == Features;
}

uint32_t FormatBlockBytes(VkFormat Format, VkImageAspectFlags Aspect) {
    if (Aspect == VK_IMAGE_ASPECT_STENCIL_BIT) return 1u;
    switch (Format) {
    case VK_FORMAT_R8_UNORM:
    case VK_FORMAT_R8_UINT:
    case VK_FORMAT_R8_SINT:
    case VK_FORMAT_R8_SNORM: return 1u;
    case VK_FORMAT_R8G8_UNORM:
    case VK_FORMAT_R8G8_UINT:
    case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R16_SFLOAT:
    case VK_FORMAT_R16_UNORM:
    case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R5G6B5_UNORM_PACK16:
    case VK_FORMAT_D16_UNORM:
    case VK_FORMAT_R8G8_SNORM:
    case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R16_SNORM:
    case VK_FORMAT_R4G4B4A4_UNORM_PACK16:
    case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
    case VK_FORMAT_R5G5B5A1_UNORM_PACK16: return 2u;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
    case VK_FORMAT_R16G16B16A16_UNORM:
    case VK_FORMAT_R16G16B16A16_UINT:
    case VK_FORMAT_R32G32_SFLOAT:
    case VK_FORMAT_R32G32_UINT:
    case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R16G16B16A16_SINT:
    case VK_FORMAT_R16G16B16A16_SNORM:
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
    case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
    case VK_FORMAT_BC4_UNORM_BLOCK:
    case VK_FORMAT_BC4_SNORM_BLOCK: return 8u;
    case VK_FORMAT_R32G32B32A32_SFLOAT:
    case VK_FORMAT_R32G32B32A32_UINT:
    case VK_FORMAT_R32G32B32A32_SINT:
    case VK_FORMAT_BC2_UNORM_BLOCK:
    case VK_FORMAT_BC2_SRGB_BLOCK:
    case VK_FORMAT_BC3_UNORM_BLOCK:
    case VK_FORMAT_BC3_SRGB_BLOCK:
    case VK_FORMAT_BC5_UNORM_BLOCK:
    case VK_FORMAT_BC5_SNORM_BLOCK:
    case VK_FORMAT_BC7_UNORM_BLOCK: return 16u;
    case VK_FORMAT_R32G32B32_SFLOAT:
    case VK_FORMAT_R32G32B32_UINT: return 12u;
    default: return 4u;
    }
}

} // namespace SplatPortEngine::Renderer::Vulkan
