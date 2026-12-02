#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

uint32_t AdjustTextureCompSel(uint32_t Gx2Format, uint32_t CompSel) {
    switch (Gx2Format) {
    case 0x0001u: // R8_UNORM
    case 0x0201u: // R8_SNORM
    case 0x0034u: // BC4_UNORM
    case 0x0234u: // BC4_SNORM
        if (CompSel >= 1u && CompSel <= 3u) return 0u;
        return CompSel;
    case 0x0035u: // BC5_UNORM
    case 0x0235u: // BC5_SNORM
        if (CompSel == 3u) return 1u;
        return CompSel;
    case 0x000Au: // A1_B5_G5_R5_UNORM
    case 0x0019u: // A2_B10_G10_R10_UNORM
    case 0x0419u: // A2_B10_G10_R10_SRGB
    case 0x0119u: // A2_B10_G10_R10_UINT
        if (CompSel <= 3u) return 3u - CompSel;
        return CompSel;
    case 0x0002u: // R4_G4_UNORM
        if (CompSel == 0u) return 1u;
        if (CompSel == 1u) return 0u;
        return CompSel;
    case 0x0111u: // X24_G8_UINT
        if (CompSel <= 3u) return 3u;
        return CompSel;
    default: return CompSel;
    }
}

bool IsSignedIntVkFormat(VkFormat Format) {
    switch (Format) {
    case VK_FORMAT_R8_SINT:
    case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R8G8B8_SINT:
    case VK_FORMAT_R8G8B8A8_SINT:
    case VK_FORMAT_B8G8R8A8_SINT:
    case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R16G16_SINT:
    case VK_FORMAT_R16G16B16_SINT:
    case VK_FORMAT_R16G16B16A16_SINT:
    case VK_FORMAT_R32_SINT:
    case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R32G32B32_SINT:
    case VK_FORMAT_R32G32B32A32_SINT: return true;
    default: return false;
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
