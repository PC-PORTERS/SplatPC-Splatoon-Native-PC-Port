#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

bool TryBindDepthArrayAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, uint32_t ImgPtr,
                            uint32_t FirstSlice, uint32_t W, uint32_t H, uint32_t Layers, uint32_t MipLevels,
                            uint32_t Fmt, uint32_t Word4) {
    auto& S = State();
    const uint32_t Pitch = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Pitch);
    const uint32_t Aa = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Aa);
    const uint32_t FirstMip = ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewMip);
    const uint32_t ViewMips = std::max(1u, ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewNumMips));
    auto Matches = [&](const ColorImageKey& Key) {
        return Key[1] == Fmt && Key[2] == W && Key[3] == H && Key[4] == Pitch && Key[8] == Aa && Key[5] < MipLevels &&
               Key[5] >= FirstMip && Key[5] - FirstMip < ViewMips && Key[6] >= FirstSlice &&
               Key[6] - FirstSlice < Layers && std::max(1u, Key[7]) == 1u;
    };

    const DepthAddrBucket* DBucket = S.FindDepthBucket(ImgPtr);
    if (!DBucket) return false;
    DepthTarget* Source = nullptr;
    for (const auto* Pair : DBucket->Entries) {
        if (Matches(Pair->first)) {
            Source = const_cast<DepthTarget*>(&Pair->second);
            break;
        }
    }
    if (!Source) return false;

    const bool SameStorage = Entry.Img.Handle && Entry.Img.Desc.Format == Source->Format && Entry.Img.Desc.Width == W &&
                             Entry.Img.Desc.Height == H && Entry.Img.Desc.Layers == Layers &&
                             Entry.Img.Desc.Levels == MipLevels;
    if (!EnsureTextureStorage(Entry, TexTarget::Texture2DArray, Source->Format, W, H, Layers, MipLevels, true)) {
        return false;
    }
    if (!SameStorage) ClearImageDepth(Entry.Img, 0.0f, 0);

    Entry.Tex.ViewFormat = Source->Format;
    Entry.Tex.Levels = MipLevels;
    Entry.Tex.Layers = Layers;
    Entry.Tex.Depth = true;
    Entry.Tex.Integer = Entry.Tex.Compressed = false;
    Entry.Tex.CompleteStorage = true;
    Entry.Tex.Swizzle = Word4;
    Entry.Tex.Params = TexParams{};
    Entry.Tex.Params.MinFilter = Entry.Tex.Params.MagFilter = VK_FILTER_NEAREST;
    Entry.Tex.Params.BaseLevel = std::min(FirstMip, MipLevels - 1u);
    Entry.Tex.Params.MaxLevel =
        Entry.Tex.Params.BaseLevel + std::min(ViewMips, MipLevels - Entry.Tex.Params.BaseLevel) - 1u;
    BindUnit(Slot, &Entry.Tex);

    for (const auto* Pair : DBucket->Entries) {
        const auto& Key = Pair->first;
        const auto& DConst = Pair->second;
        if (!Matches(Key) || DConst.Format != Source->Format) continue;
        auto& D = const_cast<DepthTarget&>(DConst);
        FlushPendingDepthClear(D);
        WatchAliasDepthTarget(Entry, D);
        if (Entry.CopiedDestination != Entry.Img.ContentGeneration) {
            Entry.CopiedSources.clear();
            Entry.CopiedDestination = Entry.Img.ContentGeneration;
        }
        const auto PrevIt = Entry.CopiedSources.find(D.Id);
        if (PrevIt != Entry.CopiedSources.end() && PrevIt->second == D.Img.ContentGeneration) continue;
        EndRendering();
        VkImageCopy Region{};
        Region.srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        Region.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, Key[5], Key[6] - FirstSlice, 1};
        Region.extent = {D.Width, D.Height, 1};
        if (D.Img.Desc.Width == D.Width && D.Img.Desc.Height == D.Height) {
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(D.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                  VK_ACCESS_2_TRANSFER_READ_BIT);
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Entry.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                   VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
            vkCmdCopyImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), D.Img.Handle,
                           VK_IMAGE_LAYOUT_GENERAL, Entry.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Entry.Img);
        } else if (::SplatPortEngine::Renderer::Vulkan::FormatSupports(D.Format, VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                                                                     VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(D.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                  VK_ACCESS_2_TRANSFER_READ_BIT);
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Entry.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                   VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
            VkImageBlit Blit{};
            Blit.srcSubresource = Region.srcSubresource;
            Blit.dstSubresource = Region.dstSubresource;
            Blit.srcOffsets[1] = {int32_t(D.Img.Desc.Width), int32_t(D.Img.Desc.Height), 1};
            Blit.dstOffsets[1] = {int32_t(D.Width), int32_t(D.Height), 1};
            vkCmdBlitImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), D.Img.Handle,
                           VK_IMAGE_LAYOUT_GENERAL, Entry.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Blit,
                           VK_FILTER_NEAREST);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Entry.Img);
        } else if (!DepthToDepthPass(D, Entry.Img, Key[5], Key[6] - FirstSlice)) {
            return true;
        }
        Entry.CopiedDestination = Entry.Img.ContentGeneration;
        Entry.CopiedSources[D.Id] = D.Img.ContentGeneration;
        WatchAliasDepthTarget(Entry, D);
    }
    Entry.AliasWatchesValid = true;
    return true;
}

bool TryCopyShadowDepthDirect(const TexObject& Source, ::SplatPortEngine::Renderer::Vulkan::Image& Dst,
                              VkFormat DstFmt) {
    const auto* Entry = static_cast<const TextureEntry*>(Source.OwnerEntry);
    if (!Entry || Entry->AliasSliceColors.size() != Dst.Desc.Layers || Dst.Desc.Levels != 1u ||
        Dst.Desc.Type != VK_IMAGE_TYPE_2D) {
        return false;
    }
    for (uint32_t L = 0u; L < Dst.Desc.Layers; ++L) {
        ColorTarget* Cb = Entry->AliasSliceColors[L];
        if (!Cb || !Cb->DepthAliasSource || Cb->Img.ContentGeneration != Cb->DepthAliasDstGen) return false;
        DepthTarget* D = Cb->DepthAliasSource;
        if (!D->Img.Handle || D->Format != DstFmt || D->Img.ContentGeneration != Cb->DepthAliasSrcGen ||
            D->Img.Desc.Width != Dst.Desc.Width || D->Img.Desc.Height != Dst.Desc.Height) {
            return false;
        }
    }
    EndRendering();
    std::vector<::SplatPortEngine::Renderer::Vulkan::Image*> SrcImgs;
    SrcImgs.reserve(Dst.Desc.Layers);
    for (uint32_t L = 0u; L < Dst.Desc.Layers; ++L) {
        DepthTarget* D = Entry->AliasSliceColors[L]->DepthAliasSource;
        FlushPendingDepthClear(*D);
        SrcImgs.push_back(&D->Img);
    }
    VkCommandBuffer Cmd = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImagesForRead(
        SrcImgs.data(), SrcImgs.size(), VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Dst, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
    for (uint32_t L = 0u; L < Dst.Desc.Layers; ++L) {
        DepthTarget* D = Entry->AliasSliceColors[L]->DepthAliasSource;
        VkImageCopy Region{};
        Region.srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0u, 0u, 1u};
        Region.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0u, L, 1u};
        Region.extent = {Dst.Desc.Width, Dst.Desc.Height, 1u};
        vkCmdCopyImage(Cmd, D->Img.Handle, VK_IMAGE_LAYOUT_GENERAL, Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u, &Region);
    }
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Dst);
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
