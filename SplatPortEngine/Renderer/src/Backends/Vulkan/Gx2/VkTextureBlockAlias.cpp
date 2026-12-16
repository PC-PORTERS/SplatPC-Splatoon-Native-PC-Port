#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkTextureBlockCopy.hpp"

#include <algorithm>
#include <optional>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace AliasDetail {
std::vector<CompressedSliceCopy> Copies;
} // namespace AliasDetail

bool TryBindCompressedColorAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, TexTarget Target, uint32_t W,
                                 uint32_t H, uint32_t Layers, uint32_t MipLevels, uint32_t Fmt, uint32_t Word4) {
    if (Target != TexTarget::Texture2D && Target != TexTarget::Texture2DArray && Target != TexTarget::TextureCubeArray)
        return false;
    const auto Compressed = GetVkFormat(Fmt);
    if (!Compressed.Compressed) return false;

    auto& S = State();
    const uint32_t ImgPtr = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Image);
    const uint32_t MipPtr = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Mipmaps);
    const uint32_t Aa = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Aa);
    const uint32_t Pitch = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Pitch);
    const uint32_t SurfaceLayers = std::max(1u, ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Depth));
    const uint32_t FirstSlice =
        std::min(SurfaceLayers - 1u, ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewFirstSlice));

    AliasDetail::Copies.clear();
    auto CollectAtAddr = [&](uint32_t Addr, int32_t ForcedMip) {
        if (!Addr) return;
        const ColorAddrBucket* Bucket = S.FindColorBucket(Addr);
        if (!Bucket) return;
        for (const auto* Pair : Bucket->Entries) {
            const auto& Key = Pair->first;
            auto& Cb = const_cast<ColorTarget&>(Pair->second);
            if (!Cb.Img.Handle || Key[8] != Aa || std::max(1u, Key[7]) != 1u || Key[6] < FirstSlice ||
                Key[6] - FirstSlice >= Layers) {
                continue;
            }
            const uint32_t DstMip = ForcedMip >= 0 ? uint32_t(ForcedMip) : Key[5];
            if (DstMip >= MipLevels) continue;
            const uint32_t Mw = std::max(1u, W >> DstMip), Mh = std::max(1u, H >> DstMip);
            const auto SrcFmt = GetVkFormat(Key[1]);
            const bool BlockEnc = !SrcFmt.Compressed && !SrcFmt.Depth && SrcFmt.Bpp == Compressed.Block &&
                                  Cb.Width == (Mw + 3u) / 4u && Cb.Height == (Mh + 3u) / 4u;
            const bool DirectComp =
                (Key[1] == Fmt) && Cb.Width == Mw && Cb.Height == Mh && (ForcedMip >= 0 || Key[4] == Pitch);
            if (BlockEnc || DirectComp) AliasDetail::Copies.push_back({&Cb, DstMip, Key[6] - FirstSlice, BlockEnc});
        }
    };

    CollectAtAddr(ImgPtr, -1);
    if (MipLevels > 1u && MipPtr && MipPtr != ImgPtr) {
        CollectAtAddr(MipPtr, 1);
        std::optional<Renderer::Gx2::SurfaceLayout> Layout;
        bool LayoutComputed = false;
        for (uint32_t M = 2u; M < MipLevels; ++M) {
            uint32_t Off = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::MipOffsets + 4u * (M - 1u));
            if (!Off) {
                if (!LayoutComputed) {
                    const uint32_t Dim = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Dim);
                    const uint32_t Use = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Use);
                    const uint32_t Tile = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::TileMode);
                    const uint32_t Swizzle = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Swizzle);
                    Layout = Renderer::Gx2::CalcSurfaceLayout(
                        {Dim, W, H, SurfaceLayers, MipLevels, Fmt, Aa, Use, Tile, Swizzle});
                    LayoutComputed = true;
                }
                if (Layout) Off = Layout->MipOffsets[M - 1u];
            }
            if (Off) CollectAtAddr(MipPtr + Off, int32_t(M));
        }
    }
    if (AliasDetail::Copies.empty()) return false;

    const auto& D = Entry.Img.Desc;
    const bool CubeWant = (Target == TexTarget::TextureCubeArray);
    const bool HadSame = Entry.Img.Handle && D.Format == Compressed.Format && D.Width == W && D.Height == H &&
                         D.Layers == Layers && D.Levels == MipLevels &&
                         ((D.Flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) != 0u) == CubeWant;
    if (!EnsureTextureStorage(Entry, Target, Compressed.Format, W, H, Layers, MipLevels, false)) return false;
    if (!HadSame) ClearImageColor(Entry.Img, VkClearColorValue{});

    if (Entry.CopiedDestination != Entry.Img.ContentGeneration) {
        Entry.CopiedSources.clear();
        Entry.CopiedDestination = Entry.Img.ContentGeneration;
    }
    CopyCompressedAliasSlices(Entry, AliasDetail::Copies, W, H, Compressed.Block);
    Entry.CopiedDestination = Entry.Img.ContentGeneration;
    Entry.AliasWatchesValid = true;
    Entry.ImageAddr = ImgPtr;
    Entry.ImageSize = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::ImageSize);
    Entry.MipAddr = MipPtr;
    Entry.MipSize = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::MipmapSize);
    Entry.Width = W;
    Entry.Height = H;
    Entry.Layers = Layers;
    Entry.Format = Fmt;
    Entry.MipLevels = MipLevels;
    Entry.HashValid = Entry.Verify = false;
    Entry.InvalidateStamp =
        TextureRegionInvalidateStamp(Entry.ImageAddr, Entry.ImageSize, Entry.MipAddr, Entry.MipSize);
    Entry.InvalidateGen = S.TexInvalidationGen;

    Entry.Tex.Gx2Format = Fmt;
    Entry.Tex.ViewFormat = Compressed.Format;
    Entry.Tex.Levels = MipLevels;
    Entry.Tex.Layers = Layers;
    Entry.Tex.Compressed = true;
    Entry.Tex.Integer = Entry.Tex.Depth = false;
    Entry.Tex.CompleteStorage = true;
    Entry.Tex.Params = TexParams{};
    Entry.Tex.Params.MinFilter = Entry.Tex.Params.MagFilter = VK_FILTER_LINEAR;
    Entry.Tex.Params.WrapS = Entry.Tex.Params.WrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (Target != TexTarget::Texture2D) Entry.Tex.Params.WrapR = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    Entry.Tex.Params.Mipmapped = MipLevels > 1u;
    Entry.Tex.Params.MipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    Entry.Tex.Params.MaxLevel = MipLevels - 1u;
    Entry.Tex.Swizzle = Word4;
    BindUnit(Slot, &Entry.Tex);
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
