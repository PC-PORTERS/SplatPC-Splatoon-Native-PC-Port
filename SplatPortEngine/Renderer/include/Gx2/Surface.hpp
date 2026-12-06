#pragma once

#include <cstdint>

namespace SplatPortEngine::Renderer::Gx2 {

// Big-endian guest GX2Surface byte offsets (0x74 bytes).
namespace SurfaceOffset {
inline constexpr uint32_t Dim = 0x00u;
inline constexpr uint32_t Width = 0x04u;
inline constexpr uint32_t Height = 0x08u;
inline constexpr uint32_t Depth = 0x0Cu;
inline constexpr uint32_t MipLevels = 0x10u;
inline constexpr uint32_t Format = 0x14u;
inline constexpr uint32_t Aa = 0x18u;
inline constexpr uint32_t Use = 0x1Cu;
inline constexpr uint32_t ImageSize = 0x20u;
inline constexpr uint32_t Image = 0x24u;
inline constexpr uint32_t MipmapSize = 0x28u;
inline constexpr uint32_t Mipmaps = 0x2Cu;
inline constexpr uint32_t TileMode = 0x30u;
inline constexpr uint32_t Swizzle = 0x34u;
inline constexpr uint32_t Alignment = 0x38u;
inline constexpr uint32_t Pitch = 0x3Cu;
inline constexpr uint32_t MipOffsets = 0x40u;
inline constexpr uint32_t SizeOf = 0x74u;
} // namespace SurfaceOffset

namespace ColorBufferOffset {
inline constexpr uint32_t Surface = 0x00u;
inline constexpr uint32_t ViewMip = 0x74u;
inline constexpr uint32_t ViewFirstSlice = 0x78u;
inline constexpr uint32_t ViewNumSlices = 0x7Cu;
inline constexpr uint32_t AaBuffer = 0x80u;
inline constexpr uint32_t AaSize = 0x84u;
inline constexpr uint32_t Regs = 0x88u;
inline constexpr uint32_t SizeOf = 0x9Cu;
} // namespace ColorBufferOffset

namespace DepthBufferOffset {
inline constexpr uint32_t Surface = 0x00u;
inline constexpr uint32_t ViewMip = 0x74u;
inline constexpr uint32_t ViewFirstSlice = 0x78u;
inline constexpr uint32_t ViewNumSlices = 0x7Cu;
inline constexpr uint32_t HizPtr = 0x80u;
inline constexpr uint32_t HizSize = 0x84u;
inline constexpr uint32_t DepthClear = 0x88u;
inline constexpr uint32_t StencilClear = 0x8Cu;
inline constexpr uint32_t Regs = 0x90u;
inline constexpr uint32_t SizeOf = 0xACu;
} // namespace DepthBufferOffset

namespace TextureOffset {
inline constexpr uint32_t Surface = 0x00u;
inline constexpr uint32_t ViewMip = 0x74u;
inline constexpr uint32_t ViewNumMips = 0x78u;
inline constexpr uint32_t ViewFirstSlice = 0x7Cu;
inline constexpr uint32_t ViewNumSlices = 0x80u;
inline constexpr uint32_t CompMap = 0x84u;
inline constexpr uint32_t Regs = 0x88u;
inline constexpr uint32_t SizeOf = 0x9Cu;
} // namespace TextureOffset

namespace SurfaceFormat {
inline constexpr uint32_t UnormR8 = 0x0001u;
inline constexpr uint32_t UnormR8G8 = 0x0007u;
inline constexpr uint32_t UnormR5G6B5 = 0x0008u;
inline constexpr uint32_t UnormR5G5B5A1 = 0x000Au;
inline constexpr uint32_t UnormR4G4B4A4 = 0x000Bu;
inline constexpr uint32_t UnormR8G8B8A8 = 0x001Au;
inline constexpr uint32_t SrgbR8G8B8A8 = 0x041Au;
inline constexpr uint32_t UnormBc1 = 0x0031u;
inline constexpr uint32_t UnormBc2 = 0x0032u;
inline constexpr uint32_t UnormBc3 = 0x0033u;
inline constexpr uint32_t UnormBc4 = 0x0034u;
inline constexpr uint32_t UnormBc5 = 0x0035u;
inline constexpr uint32_t FloatD32 = 0x080Eu;
inline constexpr uint32_t FloatD24S8 = 0x0811u;
inline constexpr uint32_t FloatR11G11B10 = 0x0816u;
inline constexpr uint32_t FloatR16 = 0x0806u;
inline constexpr uint32_t FloatR16G16 = 0x0810u;
inline constexpr uint32_t FloatR16G16B16A16 = 0x0820u;
inline constexpr uint32_t FloatR32 = 0x080Eu;
inline constexpr uint32_t FloatR32G32 = 0x081Eu;
inline constexpr uint32_t FloatR32G32B32A32 = 0x0823u;
} // namespace SurfaceFormat

enum class SurfaceDim : uint32_t {
    Texture2D = 0x01u,
    TextureCube = 0x03u,
};

enum class TileMode : uint32_t {
    Default = 0x00u,
    LinearAligned = 0x01u,
    Tiled1DThin1 = 0x02u,
    Tiled2DThin1 = 0x04u,
};

enum class PrimitiveMode : uint32_t {
    Points = 0x01u,
    Lines = 0x02u,
    LineStrip = 0x03u,
    Triangles = 0x04u,
    TriangleFan = 0x05u,
    TriangleStrip = 0x06u,
    Quads = 0x13u,
    QuadStrip = 0x14u,
};

enum class CompareFunction : uint32_t {
    Never = 0u,
    Less = 1u,
    Equal = 2u,
    LessOrEqual = 3u,
    Greater = 4u,
    NotEqual = 5u,
    GreaterOrEqual = 6u,
    Always = 7u,
};

namespace BlendMode {
inline constexpr uint32_t Zero = 0u;
inline constexpr uint32_t One = 1u;
inline constexpr uint32_t SrcColor = 2u;
inline constexpr uint32_t InvSrcColor = 3u;
inline constexpr uint32_t SrcAlpha = 4u;
inline constexpr uint32_t InvSrcAlpha = 5u;
inline constexpr uint32_t DstAlpha = 6u;
inline constexpr uint32_t InvDstAlpha = 7u;
inline constexpr uint32_t DstColor = 8u;
inline constexpr uint32_t InvDstColor = 9u;
inline constexpr uint32_t SrcAlphaSat = 10u;
inline constexpr uint32_t BothSrcAlpha = 11u;
inline constexpr uint32_t InvBothSrcAlpha = 12u;
inline constexpr uint32_t ConstantAlpha = 13u;
inline constexpr uint32_t InvConstantAlpha = 14u;
inline constexpr uint32_t Src1Color = 15u;
inline constexpr uint32_t InvSrc1Color = 16u;
inline constexpr uint32_t Src1Alpha = 17u;
inline constexpr uint32_t InvSrc1Alpha = 18u;
inline constexpr uint32_t ConstantColor = 19u;
inline constexpr uint32_t InvConstantColor = 20u;
} // namespace BlendMode

enum class BlendCombineMode : uint32_t {
    Add = 0u,
    DstMinusSrc = 1u,
    SrcMinusDst = 2u,
    Min = 3u,
    Max = 4u,
};

enum class FrontFaceMode : uint32_t {
    Ccw = 0u,
    Cw = 1u,
};

namespace ClearFlag {
inline constexpr uint32_t Depth = 0x01u;
inline constexpr uint32_t Stencil = 0x02u;
} // namespace ClearFlag

} // namespace SplatPortEngine::Renderer::Gx2
