#include "Gx2/RenderApi.hpp"
#include "Gx2/Detile.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Gx2/TexturePack.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void UploadTextureStorageAndMips(TextureEntry& Entry, uint8_t* Mem, const uint8_t* Data, TexTarget Target, uint32_t Dim,
                                 uint32_t W, uint32_t H, uint32_t SurfaceLayers, uint32_t Layers, uint32_t MipLevels,
                                 uint32_t Fmt, uint32_t FirstSlice, uint32_t ImgPtr, uint32_t ImgSz) {
    const auto Vf = GetVkFormat(Fmt);
    const uint8_t* Pixels = MemoryAccessible(Mem, ImgPtr, ImgSz ? ImgSz : 1u) ? (Mem + ImgPtr) : nullptr;
    const bool StorageOk = (!Vf.Compressed || Pixels) && (Target != TexTarget::TextureCubeArray || Layers % 6u == 0u);
    Entry.Tex.ContentHash = Entry.HashValid ? Entry.ContentHash : 0;

    if (TexturePack::Replacing() && StorageOk && Target == TexTarget::Texture2D && Layers == 1u && !Vf.Depth &&
        !Vf.Integer && Entry.Tex.ContentHash) {
        TexturePack::HdTexture Hd{};
        if (TexturePack::HdReplacement(Entry.Tex.ContentHash, Vf.Format, W, H, Hd) &&
            EnsureTextureStorage(Entry, Target, Hd.Format, Hd.Width, Hd.Height, 1u,
                                 uint32_t(Hd.Levels.size() ? Hd.Levels.size() : 1u), false)) {
            for (uint32_t L = 0; L < Hd.Levels.size(); ++L) {
                UploadImageLevel(Entry.Img, L, 0, 1, std::max(1u, Hd.Width >> L), std::max(1u, Hd.Height >> L), 1,
                                 Hd.Levels[L].data(), Hd.Levels[L].size());
            }
            Entry.Tex.ViewFormat = Hd.Format;
            Entry.Tex.Levels = uint32_t(Hd.Levels.size());
            Entry.Tex.Layers = 1u;
            Entry.Tex.Integer = Entry.Tex.Depth = false;
            Entry.Tex.Compressed = (Hd.Format == Vf.Format && Vf.Compressed);
            Entry.Tex.CompleteStorage = true;
            Entry.Tex.Params.MagFilter = Entry.Tex.Params.MinFilter = VK_FILTER_LINEAR;
            Entry.Tex.Params.Mipmapped = Hd.Levels.size() > 1u;
            Entry.Tex.Params.MipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            Entry.Tex.Params.MaxLevel = uint32_t(Hd.Levels.size() - 1u);
            return;
        }
    }

    if (!StorageOk || !EnsureTextureStorage(Entry, Target, Vf.Format, W, H, Layers, MipLevels, Vf.Depth)) {
        Entry.Tex.CompleteStorage = false;
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteTexUploadSkip(
            !StorageOk ? "storage_fail" : "create_img_fail", ImgPtr, Fmt, uint32_t(Vf.Format), Dim, W, H);
        return;
    }

    Entry.Tex.Gx2Format = Fmt;
    Entry.Tex.ViewFormat = Vf.Format;
    Entry.Tex.Levels = MipLevels;
    Entry.Tex.Layers = Layers;
    Entry.Tex.Integer = Vf.Integer;
    Entry.Tex.Depth = Vf.Depth;
    Entry.Tex.Compressed = Vf.Compressed;
    Entry.Tex.CompleteStorage = true;

    DetileDesc D{};
    D.Width = Vf.Compressed ? (W + 3u) / 4u : W;
    D.Height = Vf.Compressed ? (H + 3u) / 4u : H;
    D.Pitch = ReadDescriptorWord(Data, SurfaceOffset::Pitch);
    D.BitsPerElement = Vf.Compressed ? Vf.Block * 8u : Vf.Bpp * 8u;
    D.TileMode = ReadDescriptorWord(Data, SurfaceOffset::TileMode);
    D.Swizzle = ReadDescriptorWord(Data, SurfaceOffset::Swizzle);
    D.IsDepth = Vf.Depth;
    const SurfaceDesc Sd{Dim,        W,        H,  SurfaceLayers,
                         MipLevels,  Fmt,      0u, ReadDescriptorWord(Data, SurfaceOffset::Use),
                         D.TileMode, D.Swizzle};
    const auto Layout = CalcSurfaceLayout(Sd);
    if (Layout) {
        D.SurfaceHeight = Layout->PaddedHeight;
        if (D.TileMode == 0u) D.TileMode = Layout->LevelTile[0];
        if (D.Pitch < D.Width) D.Pitch = Layout->LevelPitch[0];
    }

    const size_t SliceBytes = size_t(D.Width) * D.Height * (D.BitsPerElement / 8u);
    const size_t Level0Bytes = SliceBytes * Layers;
    const auto Span0 = (Pixels && ImgSz && !Vf.Depth)
                           ? ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Level0Bytes, 16)
                           : ::SplatPortEngine::Renderer::Vulkan::UploadSpan{};
    bool Detiled = Span0.Data && SliceBytes && Layers;
    for (unsigned Z = 0; Z < Layers && Detiled; ++Z) {
        D.Slice = FirstSlice + Z;
        Detiled = DetileMip0(D, Pixels, ImgSz, Span0.Data + Z * SliceBytes);
    }

    const uint32_t CopyLayers = (Target == TexTarget::Texture3D) ? 1u : Layers;
    const uint32_t CopyDepth = (Target == TexTarget::Texture3D) ? Layers : 1u;
    if (Vf.Depth) {
        ClearImageDepth(Entry.Img, 0.0f, 0);
    } else if (Detiled) {
        UploadImageSpan(Entry.Img, 0, 0, CopyLayers, W, H, CopyDepth, Span0);
        if (Target == TexTarget::Texture2D && Layers == 1u) {
            uint64_t PackHash = 0;
            if (TexturePack::Dumping() && TextureContentHash(Mem, Data, PackHash))
                TexturePack::Dump(PackHash, Vf.Format, W, H, Span0.Data, Level0Bytes);
            std::vector<uint8_t> Replaced;
            if (TexturePack::Replacing() && TextureContentHash(Mem, Data, PackHash) &&
                TexturePack::Replacement(PackHash, Vf.Format, W, H, Level0Bytes, Replaced)) {
                UploadImageLevel(Entry.Img, 0, 0, 1, W, H, 1, Replaced.data(), Replaced.size());
            }
        }
    } else if (Pixels && (!Vf.Compressed || Target != TexTarget::Texture2D || Level0Bytes <= ImgSz)) {
        if (ImgSz > 0u && ImgSz < Level0Bytes) {
            std::vector<uint8_t> Padded(Level0Bytes);
            std::memcpy(Padded.data(), Pixels, ImgSz);
            UploadImageLevel(Entry.Img, 0, 0, CopyLayers, W, H, CopyDepth, Padded.data(), Level0Bytes);
        } else if (MemoryAccessible(Mem, ImgPtr, uint32_t(Level0Bytes))) {
            UploadImageLevel(Entry.Img, 0, 0, CopyLayers, W, H, CopyDepth, Pixels, Level0Bytes);
        } else {
            ClearImageColor(Entry.Img, VkClearColorValue{});
        }
    } else {
        ClearImageColor(Entry.Img, VkClearColorValue{});
    }

    const uint32_t RawMipPtr = ReadDescriptorWord(Data, SurfaceOffset::Mipmaps);
    const uint32_t MipBytes = ReadDescriptorWord(Data, SurfaceOffset::MipmapSize);
    const uint32_t BaseTile = D.TileMode;
    uint32_t MipPtr = RawMipPtr;
    uint32_t MipSwizzle = Layout ? Layout->Swizzle : D.Swizzle;
    if (BaseTile >= 4u && BaseTile <= 15u && Layout && MipLevels > 1u && Layout->LevelTile[1] >= 4u &&
        Layout->LevelTile[1] <= 15u) {
        MipSwizzle = RawMipPtr & 0x700u;
        MipPtr &= ~0x700u;
    }
    uint32_t UploadedLevels = 1u;
    for (uint32_t Level = 1u; Level < MipLevels && !Vf.Depth; ++Level) {
        uint32_t Offset = (Level == 1u) ? 0u : ReadDescriptorWord(Data, SurfaceOffset::MipOffsets + 4u * (Level - 1u));
        if (Level >= 2u && Offset == 0u && Layout) Offset = Layout->MipOffsets[Level - 1u];
        if (!Layout || !MipPtr || !MipBytes || Offset >= MipBytes || !MemoryAccessible(Mem, MipPtr, MipBytes)) break;
        const uint32_t Mw = std::max(1u, W >> Level);
        const uint32_t Mh = std::max(1u, H >> Level);
        const uint32_t Ml = (Dim == 2u) ? std::max(1u, Layers >> Level) : Layers;
        D.Width = Vf.Compressed ? (Mw + 3u) / 4u : Mw;
        D.Height = Vf.Compressed ? (Mh + 3u) / 4u : Mh;
        const size_t Plane = size_t(D.Width) * D.Height * (D.BitsPerElement / 8u);
        const auto Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Plane * Ml, 16);
        if (!Span.Data) break;
        D.Pitch = Layout->LevelPitch[Level];
        D.SurfaceHeight = Layout->LevelHeight[Level];
        D.TileMode = Layout->LevelTile[Level];
        D.Swizzle = MipSwizzle;
        bool MipOk = true;
        for (unsigned Z = 0; Z < Ml && MipOk; ++Z) {
            D.Slice = FirstSlice + Z;
            MipOk = DetileMip0(D, Mem + MipPtr + Offset, MipBytes - Offset, Span.Data + Z * Plane);
        }
        if (!MipOk) break;
        UploadImageSpan(Entry.Img, Level, 0, (Target == TexTarget::Texture3D) ? 1u : Ml, Mw, Mh,
                        (Target == TexTarget::Texture3D) ? Ml : 1u, Span);
        UploadedLevels = Level + 1u;
    }

    Entry.Tex.Levels = UploadedLevels;
    Entry.Tex.Params.MinFilter = Entry.Tex.Params.MagFilter = Vf.Integer ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    Entry.Tex.Params.WrapS = Entry.Tex.Params.WrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (Target != TexTarget::Texture2D && Target != TexTarget::Texture1D)
        Entry.Tex.Params.WrapR = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    Entry.Tex.Params.BaseLevel = 0u;
    Entry.Tex.Params.MaxLevel = UploadedLevels - 1u;
    Entry.Tex.Params.Mipmapped = UploadedLevels > 1u;
    Entry.Tex.Params.MipmapMode = Vf.Integer ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
