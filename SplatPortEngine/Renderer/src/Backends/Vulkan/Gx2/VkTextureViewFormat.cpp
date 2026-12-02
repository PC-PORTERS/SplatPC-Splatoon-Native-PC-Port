#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

uint32_t AdjustTextureCompSel(uint32_t Gx2Format, uint32_t CompSel) {
    switch (Gx2Format) {
    case 0x000Au: // GX2 1_5_5_5 (A1B5G5R5) backed by VK_FORMAT_A1R5G5B5_UNORM_PACK16: swap R and B.
        if (CompSel == 0u) return 2u;
        if (CompSel == 2u) return 0u;
        return CompSel;
    case 0x000Bu: // GX2 4_4_4_4 (A4B4G4R4) backed by VK_FORMAT_R4G4B4A4_UNORM_PACK16: reverse channels.
        if (CompSel <= 3u) return 3u - CompSel;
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
