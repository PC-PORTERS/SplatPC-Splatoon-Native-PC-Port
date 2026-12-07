#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <optional>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace AliasDetail {
::SplatPortEngine::Renderer::Vulkan::Buffer BlockStaging{};
} // namespace AliasDetail

void CopyBlockEncodedImage(::SplatPortEngine::Renderer::Vulkan::Image& Src, uint32_t SrcLevel, uint32_t SrcLayer,
                           uint32_t SrcW, uint32_t SrcH, ::SplatPortEngine::Renderer::Vulkan::Image& Dst,
                           uint32_t DstLevel, uint32_t DstLayer, uint32_t DstW, uint32_t DstH, uint32_t Block) {
    EndRendering();
    VkCommandBuffer CbCmd = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Src, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                          VK_ACCESS_2_TRANSFER_READ_BIT);
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Dst, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
    if (DstW % 4u != 0u || DstH % 4u != 0u) {
        const VkDeviceSize Bytes = VkDeviceSize(SrcW) * SrcH * Block;
        if (AliasDetail::BlockStaging.Size < Bytes) {
            ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(AliasDetail::BlockStaging);
            AliasDetail::BlockStaging = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
                std::max<VkDeviceSize>(Bytes, 1u << 16),
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                ::SplatPortEngine::Renderer::Vulkan::MemoryUse::DeviceLocal);
        }
        if (AliasDetail::BlockStaging.Handle) {
            VkBufferImageCopy Out{};
            Out.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, SrcLevel, SrcLayer, 1};
            Out.imageExtent = {SrcW, SrcH, 1};
            vkCmdCopyImageToBuffer(CbCmd, Src.Handle, VK_IMAGE_LAYOUT_GENERAL, AliasDetail::BlockStaging.Handle, 1,
                                   &Out);
            VkMemoryBarrier2 MemBar{};
            MemBar.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
            MemBar.srcStageMask = MemBar.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
            MemBar.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            MemBar.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
            VkDependencyInfo Dep{};
            Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            Dep.memoryBarrierCount = 1;
            Dep.pMemoryBarriers = &MemBar;
            vkCmdPipelineBarrier2(CbCmd, &Dep);

            VkBufferImageCopy In{};
            In.bufferRowLength = SrcW * 4u;
            In.bufferImageHeight = SrcH * 4u;
            In.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, DstLevel, DstLayer, 1};
            In.imageExtent = {DstW, DstH, 1};
            vkCmdCopyBufferToImage(CbCmd, AliasDetail::BlockStaging.Handle, Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1,
                                   &In);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Dst);
            return;
        }
    }
    VkImageCopy Region{};
    Region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, SrcLevel, SrcLayer, 1};
    Region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, DstLevel, DstLayer, 1};
    Region.extent = {SrcW, SrcH, 1};
    vkCmdCopyImage(CbCmd, Src.Handle, VK_IMAGE_LAYOUT_GENERAL, Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Dst);
}

bool TryBindCompressedColorAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, TexTarget Target, uint32_t W,
                                 uint32_t H, uint32_t Layers, uint32_t MipLevels, uint32_t Fmt, uint32_t Word4) {
    if (Target != TexTarget::Texture2D && Target != TexTarget::Texture2DArray && Target != TexTarget::TextureCubeArray)
        return false;
    const auto Compressed = GetVkFormat(Fmt);
    if (!Compressed.Compressed) return false;

    auto& S = State();
    const uint32_t ImgPtr = ReadDescriptorWord(Data, SurfaceOffset::Image);
    const uint32_t MipPtr = ReadDescriptorWord(Data, SurfaceOffset::Mipmaps);
    const uint32_t Aa = ReadDescriptorWord(Data, SurfaceOffset::Aa);
    const uint32_t Pitch = ReadDescriptorWord(Data, SurfaceOffset::Pitch);
    const uint32_t SurfaceLayers = std::max(1u, ReadDescriptorWord(Data, SurfaceOffset::Depth));
    const uint32_t FirstSlice = std::min(SurfaceLayers - 1u, ReadDescriptorWord(Data, TextureOffset::ViewFirstSlice));

    struct SliceCopy {
        ColorTarget* Cb;
        uint32_t Mip;
        uint32_t Slice;
        bool BlockEnc;
    };
    std::array<SliceCopy, 32> Copies{};
    size_t CopyCount = 0u;
    auto CollectAtAddr = [&](uint32_t Addr, int32_t ForcedMip) {
        if (!Addr || CopyCount >= Copies.size()) return;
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
            if ((BlockEnc || DirectComp) && CopyCount < Copies.size()) {
                Copies[CopyCount++] = {&Cb, DstMip, Key[6] - FirstSlice, BlockEnc};
            }
        }
    };

    CollectAtAddr(ImgPtr, -1);
    if (MipLevels > 1u && MipPtr && MipPtr != ImgPtr) {
        CollectAtAddr(MipPtr, 1);
        std::optional<SurfaceLayout> Layout;
        bool LayoutComputed = false;
        for (uint32_t M = 2u; M < MipLevels; ++M) {
            uint32_t Off = ReadDescriptorWord(Data, SurfaceOffset::MipOffsets + 4u * (M - 1u));
            if (!Off) {
                if (!LayoutComputed) {
                    const uint32_t Dim = ReadDescriptorWord(Data, SurfaceOffset::Dim);
                    const uint32_t Use = ReadDescriptorWord(Data, SurfaceOffset::Use);
                    const uint32_t Tile = ReadDescriptorWord(Data, SurfaceOffset::TileMode);
                    const uint32_t Swizzle = ReadDescriptorWord(Data, SurfaceOffset::Swizzle);
                    Layout = CalcSurfaceLayout({Dim, W, H, SurfaceLayers, MipLevels, Fmt, Aa, Use, Tile, Swizzle});
                    LayoutComputed = true;
                }
                if (Layout) Off = Layout->MipOffsets[M - 1u];
            }
            if (Off) CollectAtAddr(MipPtr + Off, int32_t(M));
        }
    }
    if (CopyCount == 0u) return false;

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
    bool Copied = false;
    for (size_t CopyIdx = 0u; CopyIdx < CopyCount; ++CopyIdx) {
        const auto& Item = Copies[CopyIdx];
        FlushPendingColorClear(*Item.Cb);
        WatchAliasColorTarget(Entry, *Item.Cb);
        const auto PrevIt = Entry.CopiedSources.find(Item.Cb->Id);
        if (!Copied && PrevIt != Entry.CopiedSources.end() && PrevIt->second == Item.Cb->Img.ContentGeneration)
            continue;
        const uint32_t Mw = std::max(1u, W >> Item.Mip), Mh = std::max(1u, H >> Item.Mip);
        if (Item.BlockEnc) {
            CopyBlockEncodedImage(Item.Cb->Img, 0u, 0u, Item.Cb->Width, Item.Cb->Height, Entry.Img, Item.Mip,
                                  Item.Slice, Mw, Mh, Compressed.Block);
        } else {
            EndRendering();
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Item.Cb->Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                  VK_ACCESS_2_TRANSFER_READ_BIT);
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Entry.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                   VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
            VkImageCopy Region{};
            Region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
            Region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, Item.Mip, Item.Slice, 1u};
            Region.extent = {std::min(Item.Cb->Width, Mw), std::min(Item.Cb->Height, Mh), 1u};
            vkCmdCopyImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), Item.Cb->Img.Handle,
                           VK_IMAGE_LAYOUT_GENERAL, Entry.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Entry.Img);
        }
        Entry.CopiedDestination = Entry.Img.ContentGeneration;
        Entry.CopiedSources[Item.Cb->Id] = Item.Cb->Img.ContentGeneration;
        WatchAliasColorTarget(Entry, *Item.Cb);
        Copied = true;
    }
    Entry.AliasWatchesValid = true;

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

void ShutdownAliasStaging() {
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(AliasDetail::BlockStaging);
    AliasDetail::BlockStaging = {};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
