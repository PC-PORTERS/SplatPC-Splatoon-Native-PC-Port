#include "Gx2/RenderApi.hpp"
#include "Gx2/Detile.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {
struct CpuSurfaceLevel {
    uint32_t Address{0};
    uint32_t Available{0};
    Renderer::Gx2::DetileDesc Elements{};
};

static std::optional<CpuSurfaceLevel> ResolveCpuLevel(const uint8_t* Surface, uint32_t Mip, uint32_t Slice,
                                                      uint8_t* Mem) {
    const uint32_t Dim = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Dim);
    const uint32_t W = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Width);
    const uint32_t H = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Height);
    const uint32_t D = std::max(1u, Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Depth));
    const uint32_t Mips = std::max(1u, Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::MipLevels));
    const uint32_t Fmt = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Format);
    const uint32_t Use = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Use);
    const uint32_t Tile = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::TileMode);
    const uint32_t Swizzle = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Swizzle);
    const uint32_t Aa = Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Aa);
    if (Aa || !W || !H || Mip >= Mips || Mip >= 14u) return std::nullopt;

    const uint32_t Slices = (Dim == 2u) ? std::max(1u, D >> Mip) : D;
    if (Slice >= Slices) return std::nullopt;
    const auto Vf = Internal::GetVkFormat(Fmt);
    if (Vf.Compressed || !Vf.Bpp) return std::nullopt;
    const auto Layout = Renderer::Gx2::CalcSurfaceLayout({Dim, W, H, D, Mips, Fmt, Aa, Use, Tile, Swizzle});
    if (!Layout) return std::nullopt;

    CpuSurfaceLevel Lvl{};
    Lvl.Elements.Width = std::max(1u, W >> Mip);
    Lvl.Elements.Height = std::max(1u, H >> Mip);
    Lvl.Elements.BitsPerElement = Vf.Bpp * 8u;
    Lvl.Elements.Pitch =
        Mip ? Layout->LevelPitch[Mip] : Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::Pitch);
    Lvl.Elements.SurfaceHeight = Layout->LevelHeight[Mip];
    Lvl.Elements.TileMode = Layout->LevelTile[Mip];
    Lvl.Elements.Swizzle = Swizzle;
    Lvl.Elements.IsDepth = Vf.Depth;
    Lvl.Elements.Slice = Slice;

    const uint32_t Base = Internal::ReadDescriptorWord(Surface, Mip ? Renderer::Gx2::SurfaceOffset::Mipmaps
                                                                    : Renderer::Gx2::SurfaceOffset::Image);
    const uint32_t Size = Internal::ReadDescriptorWord(Surface, Mip ? Renderer::Gx2::SurfaceOffset::MipmapSize
                                                                    : Renderer::Gx2::SurfaceOffset::ImageSize);
    const uint32_t Off =
        (Mip > 1u) ? Internal::ReadDescriptorWord(Surface, Renderer::Gx2::SurfaceOffset::MipOffsets + 4u * (Mip - 1u))
                   : 0u;
    if (!Base || Off >= Size || uint64_t(Base) + Off > UINT32_MAX || !Internal::MemoryAccessible(Mem, Base, Size))
        return std::nullopt;
    Lvl.Address = Base + Off;
    Lvl.Available = Size - Off;
    return Lvl;
}

bool CopyCpuSurface(const uint8_t* Src, uint32_t SrcMip, uint32_t SrcSlice, const uint8_t* Dst, uint32_t DstMip,
                    uint32_t DstSlice, uint8_t* Mem) {
    const auto Source = ResolveCpuLevel(Src, SrcMip, SrcSlice, Mem);
    const auto Dest = ResolveCpuLevel(Dst, DstMip, DstSlice, Mem);
    if (!Source || !Dest || Source->Elements.Width != Dest->Elements.Width ||
        Source->Elements.Height != Dest->Elements.Height ||
        Source->Elements.BitsPerElement != Dest->Elements.BitsPerElement || Source->Elements.IsDepth ||
        Dest->Elements.IsDepth) {
        return false;
    }

    const size_t Bytes =
        size_t(Source->Elements.Width) * Source->Elements.Height * (Source->Elements.BitsPerElement / 8u);
    std::vector<uint8_t> Linear;
    const uint32_t Img = Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::Image);
    const uint32_t Fmt = Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::Format);
    const uint32_t Pitch = Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::Pitch);
    const uint32_t W = Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::Width);
    const uint32_t H = Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::Height);
    ColorTarget* Live = nullptr;
    ColorImageKey Low{};
    Low[0] = Img;
    auto& CbMap = Internal::State().CbMap;
    for (auto It = CbMap.lower_bound(Low); It != CbMap.end() && It->first[0] == Img; ++It) {
        const auto& K = It->first;
        if (K[1] == Fmt && K[2] == W && K[3] == H && K[4] == Pitch && K[5] == SrcMip && K[6] == SrcSlice &&
            std::max(1u, K[7]) == 1u && !K[8]) {
            Live = &It->second;
            break;
        }
    }
    if (Live) {
        Renderer::Gx2::PerfScope Readback(Renderer::Gx2::PerfSlot::TexReadback);
        Internal::FlushPendingColorClear(*Live);
        Internal::EndRendering();
        const auto& Image = Live->Img;
        if (!::SplatPortEngine::Renderer::Vulkan::ReadImageSubresource(Live->Img, VK_IMAGE_ASPECT_COLOR_BIT, 0, 0,
                                                                       Image.Desc.Width, Image.Desc.Height, Linear)) {
            return false;
        }
        if (Image.Desc.Width != Live->Width || Image.Desc.Height != Live->Height) {
            Linear = Renderer::Gx2::ResizeTexels(Linear.data(), Image.Desc.Width, Image.Desc.Height, Live->Width,
                                                 Live->Height, Live->Fmt.Bpp);
        }
        if (Linear.size() < Bytes) return false;
        Linear.resize(Bytes);
    } else {
        Linear.resize(Bytes);
        if (!Renderer::Gx2::DetileMip0(Source->Elements, Mem + Source->Address, Source->Available, Linear.data()))
            return false;
    }

    if (Renderer::Gx2::FrameInterp::IsReplaying()) return true;
    const size_t Bpp = Dest->Elements.BitsPerElement / 8u;
    const size_t RowBytes = size_t(Dest->Elements.Width) * Bpp;
    const size_t PitchBytes = size_t(Dest->Elements.Pitch) * Bpp;
    if (Dest->Elements.TileMode <= 1u || Dest->Elements.TileMode == 16u) {
        const size_t BaseOff = size_t(Dest->Elements.Slice) * Dest->Elements.SurfaceHeight * PitchBytes;
        for (uint32_t Y = 0u; Y < Dest->Elements.Height; ++Y) {
            const size_t Off = BaseOff + size_t(Y) * PitchBytes;
            if (Off + RowBytes > Dest->Available) return false;
            Internal::WriteGuestMemory(Mem, Dest->Address + uint32_t(Off), Linear.data() + size_t(Y) * RowBytes,
                                       uint32_t(RowBytes));
        }
    } else {
        std::vector<uint8_t> Tiled(Mem + Dest->Address, Mem + Dest->Address + Dest->Available);
        if (!Renderer::Gx2::RetileMip0(Dest->Elements, Linear.data(), Tiled.data(), Tiled.size())) return false;
        Internal::WriteGuestMemory(Mem, Dest->Address, Tiled.data(), static_cast<uint32_t>(Tiled.size()));
    }
    Invalidate(0xC7u, Dest->Address, Dest->Available);

    const uint32_t DstImg = Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::Image);
    const uint32_t DstFmt = Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::Format);
    const uint32_t DstW = Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::Width);
    const uint32_t DstH = Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::Height);
    const uint32_t DstPitch = Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::Pitch);
    ColorImageKey DstLow{};
    DstLow[0] = DstImg;
    for (auto It = CbMap.lower_bound(DstLow); It != CbMap.end() && It->first[0] == DstImg; ++It) {
        const auto& K = It->first;
        if (K[1] == DstFmt && K[2] == DstW && K[3] == DstH && K[4] == DstPitch && K[5] == DstMip && K[6] == DstSlice &&
            std::max(1u, K[7]) == 1u && It->second.Img.Handle) {
            Internal::UploadImageLevel(It->second.Img, 0, 0, 1, Dest->Elements.Width, Dest->Elements.Height, 1,
                                       Linear.data(), Linear.size());
        }
    }
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
