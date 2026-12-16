#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Gx2/Surface.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkDevice.hpp"

#include <mutex>
#include <set>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace FormatDetail {
std::mutex UnknownMutex;
std::set<uint32_t> UnknownFormats;
} // namespace FormatDetail

VkFormatInfo GetVkFormat(uint32_t Gx2Format) {
    VkFormatInfo Info{};
    auto Set = [&](VkFormat Format, uint32_t Bpp) {
        Info.Format = Format;
        Info.Attachment = Format;
        Info.Bpp = Bpp;
    };
    auto SetInt = [&](VkFormat Format, uint32_t Bpp) {
        Set(Format, Bpp);
        Info.Integer = true;
    };
    auto Compressed = [&](VkFormat Format, uint32_t Block) {
        Info.Format = Format;
        Info.Attachment = Format;
        Info.Bpp = 0;
        Info.Compressed = true;
        Info.Block = Block;
    };

    switch (Gx2Format) {
    case Renderer::Gx2::SurfaceFormat::UnormR8: Set(VK_FORMAT_R8_UNORM, 1); break;
    case 0x0201u: Set(VK_FORMAT_R8_SNORM, 1); break;
    case 0x0101u: SetInt(VK_FORMAT_R8_UINT, 1); break;
    case 0x0301u: SetInt(VK_FORMAT_R8_SINT, 1); break;
    case 0x0005u: Set(VK_FORMAT_R16_UNORM, 2); break;
    case 0x0205u: Set(VK_FORMAT_R16_SNORM, 2); break;
    case 0x0105u: SetInt(VK_FORMAT_R16_UINT, 2); break;
    case 0x0305u: SetInt(VK_FORMAT_R16_SINT, 2); break;
    case Renderer::Gx2::SurfaceFormat::UnormR8G8: Set(VK_FORMAT_R8G8_UNORM, 2); break;
    case 0x0207u: Set(VK_FORMAT_R8G8_SNORM, 2); break;
    case 0x0107u: SetInt(VK_FORMAT_R8G8_UINT, 2); break;
    case 0x0307u: SetInt(VK_FORMAT_R8G8_SINT, 2); break;
    case Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8: Set(VK_FORMAT_R8G8B8A8_UNORM, 4); break;
    case 0x021Au: Set(VK_FORMAT_R8G8B8A8_SNORM, 4); break;
    case 0x011Au: SetInt(VK_FORMAT_R8G8B8A8_UINT, 4); break;
    case 0x031Au: SetInt(VK_FORMAT_R8G8B8A8_SINT, 4); break;
    case 0x0122u: SetInt(VK_FORMAT_R32G32B32A32_UINT, 16); break;
    case 0x0322u: SetInt(VK_FORMAT_R32G32B32A32_SINT, 16); break;
    case 0x001Fu: Set(VK_FORMAT_R16G16B16A16_UNORM, 8); break;
    case 0x021Fu: Set(VK_FORMAT_R16G16B16A16_SNORM, 8); break;
    case 0x011Fu: SetInt(VK_FORMAT_R16G16B16A16_UINT, 8); break;
    case 0x031Fu: SetInt(VK_FORMAT_R16G16B16A16_SINT, 8); break;
    case 0x000Fu: Set(VK_FORMAT_R16G16_UNORM, 4); break;
    case 0x020Fu: Set(VK_FORMAT_R16G16_SNORM, 4); break;
    case 0x010Fu: SetInt(VK_FORMAT_R16G16_UINT, 4); break;
    case 0x030Fu: SetInt(VK_FORMAT_R16G16_SINT, 4); break;
    case 0x010Du: SetInt(VK_FORMAT_R32_UINT, 4); break;
    case 0x030Du: SetInt(VK_FORMAT_R32_SINT, 4); break;
    case 0x011Du: SetInt(VK_FORMAT_R32G32_UINT, 8); break;
    case 0x031Du: SetInt(VK_FORMAT_R32G32_SINT, 8); break;
    case Renderer::Gx2::SurfaceFormat::SrgbR8G8B8A8:
        Set(VK_FORMAT_R8G8B8A8_SRGB, 4);
        Info.Attachment = VK_FORMAT_R8G8B8A8_UNORM;
        Info.Srgb = true;
        break;
    case Renderer::Gx2::SurfaceFormat::UnormR5G6B5: Set(VK_FORMAT_R5G6B5_UNORM_PACK16, 2); break;
    case 0x000Au: Set(VK_FORMAT_A1R5G5B5_UNORM_PACK16, 2); break;
    case 0x000Bu: Set(VK_FORMAT_R4G4B4A4_UNORM_PACK16, 2); break;
    case 0x000Cu: Set(VK_FORMAT_R5G5B5A1_UNORM_PACK16, 2); break;
    case Renderer::Gx2::SurfaceFormat::UnormBc1: Compressed(VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 8); break;
    case Renderer::Gx2::SurfaceFormat::UnormBc2: Compressed(VK_FORMAT_BC2_UNORM_BLOCK, 16); break;
    case Renderer::Gx2::SurfaceFormat::UnormBc3: Compressed(VK_FORMAT_BC3_UNORM_BLOCK, 16); break;
    case 0x0431u: Compressed(VK_FORMAT_BC1_RGBA_SRGB_BLOCK, 8); break;
    case 0x0432u: Compressed(VK_FORMAT_BC2_SRGB_BLOCK, 16); break;
    case 0x0433u: Compressed(VK_FORMAT_BC3_SRGB_BLOCK, 16); break;
    case Renderer::Gx2::SurfaceFormat::UnormBc4: Compressed(VK_FORMAT_BC4_UNORM_BLOCK, 8); break;
    case 0x0234u: Compressed(VK_FORMAT_BC4_SNORM_BLOCK, 8); break;
    case Renderer::Gx2::SurfaceFormat::UnormBc5: Compressed(VK_FORMAT_BC5_UNORM_BLOCK, 16); break;
    case 0x0235u: Compressed(VK_FORMAT_BC5_SNORM_BLOCK, 16); break;
    case 0x0019u:
    case 0x0419u: Set(VK_FORMAT_A2B10G10R10_UNORM_PACK32, 4); break;
    case 0x0119u: SetInt(VK_FORMAT_A2B10G10R10_UINT_PACK32, 4); break;
    case 0x0011u:
        Set(VK_FORMAT_D24_UNORM_S8_UINT, 4);
        Info.Depth = true;
        if (::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() &&
            !::SplatPortEngine::Renderer::Vulkan::GetCaps().D24S8) {
            Info.Format = VK_FORMAT_D32_SFLOAT_S8_UINT;
            Info.Attachment = VK_FORMAT_D32_SFLOAT_S8_UINT;
        }
        break;
    case Renderer::Gx2::SurfaceFormat::FloatD24S8:
        Set(VK_FORMAT_D24_UNORM_S8_UINT, 4);
        Info.Depth = true;
        if (::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() &&
            !::SplatPortEngine::Renderer::Vulkan::GetCaps().D24S8) {
            Info.Format = VK_FORMAT_D32_SFLOAT_S8_UINT;
            Info.Attachment = VK_FORMAT_D32_SFLOAT_S8_UINT;
        }
        break;
    case 0x081Cu:
        Set(VK_FORMAT_D32_SFLOAT_S8_UINT, 4);
        Info.Depth = true;
        break;
    case Renderer::Gx2::SurfaceFormat::FloatR11G11B10: Set(VK_FORMAT_B10G11R11_UFLOAT_PACK32, 4); break;
    case Renderer::Gx2::SurfaceFormat::FloatR16: Set(VK_FORMAT_R16_SFLOAT, 2); break;
    case Renderer::Gx2::SurfaceFormat::FloatR16G16: Set(VK_FORMAT_R16G16_SFLOAT, 4); break;
    case Renderer::Gx2::SurfaceFormat::FloatR16G16B16A16: Set(VK_FORMAT_R16G16B16A16_SFLOAT, 8); break;
    case Renderer::Gx2::SurfaceFormat::FloatR32: Set(VK_FORMAT_R32_SFLOAT, 4); break;
    case Renderer::Gx2::SurfaceFormat::FloatR32G32: Set(VK_FORMAT_R32G32_SFLOAT, 8); break;
    case Renderer::Gx2::SurfaceFormat::FloatR32G32B32A32: Set(VK_FORMAT_R32G32B32A32_SFLOAT, 16); break;
    default: {
        std::lock_guard Lock(FormatDetail::UnknownMutex);
        if (FormatDetail::UnknownFormats.insert(Gx2Format).second) {
            Utils::TraceLog(Utils::LogLevel::Info, "gx2_render",
                            "Unknown GX2SurfaceFormat 0x%04X, defaulting to RGBA8\n", Gx2Format);
        }
        Set(VK_FORMAT_R8G8B8A8_UNORM, 4);
        break;
    }
    }
    return Info;
}

VkCompareOp Gx2CompareToVk(uint32_t Gx2Cmp) {
    return Gx2Cmp >= 8u ? VK_COMPARE_OP_ALWAYS : static_cast<VkCompareOp>(Gx2Cmp);
}

VkBlendFactor Gx2BlendFactorToVk(uint32_t Factor) {
    switch (Factor) {
    case Renderer::Gx2::BlendMode::Zero: return VK_BLEND_FACTOR_ZERO;
    case Renderer::Gx2::BlendMode::One: return VK_BLEND_FACTOR_ONE;
    case Renderer::Gx2::BlendMode::SrcColor: return VK_BLEND_FACTOR_SRC_COLOR;
    case Renderer::Gx2::BlendMode::InvSrcColor: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case Renderer::Gx2::BlendMode::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
    case Renderer::Gx2::BlendMode::InvSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case Renderer::Gx2::BlendMode::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
    case Renderer::Gx2::BlendMode::InvDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case Renderer::Gx2::BlendMode::DstColor: return VK_BLEND_FACTOR_DST_COLOR;
    case Renderer::Gx2::BlendMode::InvDstColor: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case Renderer::Gx2::BlendMode::SrcAlphaSat: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case Renderer::Gx2::BlendMode::ConstantColor: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case Renderer::Gx2::BlendMode::InvConstantColor: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case Renderer::Gx2::BlendMode::Src1Color: return VK_BLEND_FACTOR_SRC1_COLOR;
    case Renderer::Gx2::BlendMode::InvSrc1Color: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR;
    case Renderer::Gx2::BlendMode::Src1Alpha: return VK_BLEND_FACTOR_SRC1_ALPHA;
    case Renderer::Gx2::BlendMode::InvSrc1Alpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
    case Renderer::Gx2::BlendMode::ConstantAlpha: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case Renderer::Gx2::BlendMode::InvConstantAlpha: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    default: return VK_BLEND_FACTOR_ONE;
    }
}

VkBlendOp Gx2BlendOpToVk(uint32_t Eq) {
    // Latte COMB_FCN: 0 dst+src, 1 src-dst, 2 min, 3 max, 4 dst-src.
    switch (Eq) {
    case 1: return VK_BLEND_OP_SUBTRACT;
    case 2: return VK_BLEND_OP_MIN;
    case 3: return VK_BLEND_OP_MAX;
    case 4: return VK_BLEND_OP_REVERSE_SUBTRACT;
    default: return VK_BLEND_OP_ADD;
    }
}

VkStencilOp StencilOpToVk(uint32_t Op) {
    switch (Op & 7u) {
    case 0: return VK_STENCIL_OP_KEEP;
    case 1: return VK_STENCIL_OP_ZERO;
    case 2: return VK_STENCIL_OP_REPLACE;
    case 3: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 4: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case 5: return VK_STENCIL_OP_INVERT;
    case 6: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 7: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    default: return VK_STENCIL_OP_KEEP;
    }
}

VkPrimitiveTopology PrimitiveToVk(uint32_t Prim) {
    switch (Prim & 31u) {
    case 0x01u: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case 0x02u: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case 0x03u:
    case 0x0Du: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case 0x05u: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    case 0x06u: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case 0x13u:
    case 0x14u: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
    default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }
}

bool IsListTopology(VkPrimitiveTopology Topology) {
    return Topology == VK_PRIMITIVE_TOPOLOGY_POINT_LIST || Topology == VK_PRIMITIVE_TOPOLOGY_LINE_LIST ||
           Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST ||
           Topology == VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
}

VkFormat AttributeFormatToVk(uint32_t NativeType, uint32_t Components) {
    if (Components < 1u || Components > 4u) return VK_FORMAT_UNDEFINED;
    switch (NativeType) {
    case 0x1401u:
        return Components == 1u   ? VK_FORMAT_R8_UINT
               : Components == 2u ? VK_FORMAT_R8G8_UINT
               : Components == 3u ? VK_FORMAT_R8G8B8_UINT
                                  : VK_FORMAT_R8G8B8A8_UINT;
    case 0x1403u:
        return Components == 1u   ? VK_FORMAT_R16_UINT
               : Components == 2u ? VK_FORMAT_R16G16_UINT
               : Components == 3u ? VK_FORMAT_R16G16B16_UINT
                                  : VK_FORMAT_R16G16B16A16_UINT;
    default:
        return Components == 1u   ? VK_FORMAT_R32_UINT
               : Components == 2u ? VK_FORMAT_R32G32_UINT
               : Components == 3u ? VK_FORMAT_R32G32B32_UINT
                                  : VK_FORMAT_R32G32B32A32_UINT;
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
