#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace AliasDetail {
::SplatPortEngine::Renderer::Vulkan::Buffer BlockStaging{};
} // namespace AliasDetail

static bool TextureViewMatches(const ColorImageKey& Key, const uint8_t* Data, bool SizeFormatOnly = false) {
    const uint32_t Fmt = ReadDescriptorWord(Data, SurfaceOffset::Format);
    return Key[0] == ReadDescriptorWord(Data, SurfaceOffset::Image) && (SizeFormatOnly || Key[1] == Fmt) &&
           Key[2] == ReadDescriptorWord(Data, SurfaceOffset::Width) &&
           Key[3] == ReadDescriptorWord(Data, SurfaceOffset::Height) &&
           Key[4] == ReadDescriptorWord(Data, SurfaceOffset::Pitch) &&
           Key[5] == ReadDescriptorWord(Data, TextureOffset::ViewMip) &&
           Key[6] == ReadDescriptorWord(Data, TextureOffset::ViewFirstSlice) &&
           std::max(1u, Key[7]) == std::max(1u, ReadDescriptorWord(Data, TextureOffset::ViewNumSlices)) &&
           Key[8] == ReadDescriptorWord(Data, SurfaceOffset::Aa);
}

static void CopyCompressedTargetBlocks(ColorTarget& Cb, ::SplatPortEngine::Renderer::Vulkan::Image& Dst, uint32_t W,
                                       uint32_t H, uint32_t Block) {
    EndRendering();
    VkCommandBuffer CbCmd = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirty();
    if (W % 4u != 0u || H % 4u != 0u) {
        const VkDeviceSize Bytes = VkDeviceSize(Cb.Width) * Cb.Height * Block;
        if (AliasDetail::BlockStaging.Size < Bytes) {
            ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(AliasDetail::BlockStaging);
            AliasDetail::BlockStaging = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
                std::max<VkDeviceSize>(Bytes, 1u << 16),
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                ::SplatPortEngine::Renderer::Vulkan::MemoryUse::DeviceLocal);
        }
        if (AliasDetail::BlockStaging.Handle) {
            VkBufferImageCopy Out{};
            Out.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            Out.imageExtent = {Cb.Width, Cb.Height, 1};
            vkCmdCopyImageToBuffer(CbCmd, Cb.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, AliasDetail::BlockStaging.Handle, 1,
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
            In.bufferRowLength = Cb.Width * 4u;
            In.bufferImageHeight = Cb.Height * 4u;
            In.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            In.imageExtent = {W, H, 1};
            vkCmdCopyBufferToImage(CbCmd, AliasDetail::BlockStaging.Handle, Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1,
                                   &In);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(Dst);
            return;
        }
    }
    VkImageCopy Region{};
    Region.srcSubresource = Region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    Region.extent = {Cb.Width, Cb.Height, 1};
    vkCmdCopyImage(CbCmd, Cb.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(Dst);
}

bool TryBindDepthArrayAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, uint32_t ImgPtr,
                            uint32_t FirstSlice, uint32_t W, uint32_t H, uint32_t Layers, uint32_t MipLevels,
                            uint32_t Fmt, uint32_t Word4);

bool TryBindTargetTextureAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, TexTarget Target, uint32_t W,
                               uint32_t H, uint32_t Layers, uint32_t MipLevels, uint32_t Fmt, uint32_t Word4) {
    auto& S = State();
    const uint32_t ImgPtr = ReadDescriptorWord(Data, SurfaceOffset::Image);
    const uint32_t FirstSlice = ReadDescriptorWord(Data, TextureOffset::ViewFirstSlice);
    const uint64_t EffDepthRev = S.EffectiveDepthRevision();
    ColorImageKey Low{};
    Low[0] = ImgPtr;
    auto DepthIt =
        (Entry.DepthRevision == EffDepthRev && Entry.NoDepthAlias) ? S.DepthMap.end() : S.DepthMap.lower_bound(Low);
    const bool HasDepthAlias = (DepthIt != S.DepthMap.end() && DepthIt->first[0] == ImgPtr);
    Entry.NoDepthAlias = !HasDepthAlias;
    Entry.DepthRevision = EffDepthRev;

    if ((Target == TexTarget::Texture2D || (Target == TexTarget::Texture2DArray && Layers == 1u)) && HasDepthAlias) {
        for (; DepthIt != S.DepthMap.end() && DepthIt->first[0] == ImgPtr; ++DepthIt) {
            if (!TextureViewMatches(DepthIt->first, Data)) continue;
            auto& D = const_cast<DepthTarget&>(DepthIt->second);
            FlushPendingDepthClear(D);
            if (const auto CIt = S.CbMap.find(DepthIt->first);
                CIt != S.CbMap.end() && CIt->second.Img.ContentGeneration > D.Img.ContentGeneration) {
                continue;
            }
            TexObject* Sampled = &D.Tex;
            if (Target == TexTarget::Texture2DArray) {
                auto& View = S.DepthViews[{D.Id, uint32_t(Target), Word4}];
                if (!View.Id) {
                    View = D.Tex;
                    View.Id = S.NextObjectId++;
                    View.Target = Target;
                    View.Layers = 1u;
                }
                Sampled = &View;
            }
            Sampled->Swizzle = Word4;
            BindUnit(Slot, Sampled);
            return true;
        }
    }

    if (Target == TexTarget::Texture2DArray && HasDepthAlias &&
        TryBindDepthArrayAlias(Entry, Slot, Data, ImgPtr, FirstSlice, W, H, Layers, MipLevels, Fmt, Word4)) {
        return true;
    }

    const uint64_t EffColorRev = S.EffectiveColorRevision();
    auto ColorIt =
        (Entry.ColorRevision == EffColorRev && Entry.NoColorAlias) ? S.CbMap.end() : S.CbMap.lower_bound(Low);
    const bool HasColorAlias = (ColorIt != S.CbMap.end() && ColorIt->first[0] == ImgPtr);
    Entry.NoColorAlias = !HasColorAlias;
    Entry.ColorRevision = EffColorRev;

    if (Target == TexTarget::Texture2D && HasColorAlias) {
        const auto Compressed = GetVkFormat(Fmt);
        const bool Dest32 = (Fmt == 0x122u || Fmt == 0x322u || Fmt == 0x823u);
        for (; ColorIt != S.CbMap.end() && ColorIt->first[0] == ImgPtr; ++ColorIt) {
            const auto& Key = ColorIt->first;
            auto& Cb = const_cast<ColorTarget&>(ColorIt->second);
            const bool BlockEnc = Compressed.Compressed &&
                                  ((Key[1] == 0x11Fu && Compressed.Block == 8u) ||
                                   ((Key[1] == 0x122u || Key[1] == 0x322u) && Compressed.Block == 16u)) &&
                                  Key[4] == ReadDescriptorWord(Data, SurfaceOffset::Pitch) &&
                                  Key[5] == ReadDescriptorWord(Data, TextureOffset::ViewMip) &&
                                  Key[6] == ReadDescriptorWord(Data, TextureOffset::ViewFirstSlice) &&
                                  Key[8] == ReadDescriptorWord(Data, SurfaceOffset::Aa);
            if (BlockEnc && Cb.Width == (W + 3u) / 4u && Cb.Height == (H + 3u) / 4u &&
                EnsureTextureStorage(Entry, TexTarget::Texture2D, Compressed.Format, W, H, 1, 1, false)) {
                if (Entry.CopiedDestination != Entry.Img.ContentGeneration) {
                    Entry.CopiedSources.clear();
                    Entry.CopiedDestination = Entry.Img.ContentGeneration;
                }
                const auto PrevIt = Entry.CopiedSources.find(Cb.Id);
                if (PrevIt == Entry.CopiedSources.end() || PrevIt->second != Cb.Img.ContentGeneration) {
                    FlushPendingColorClear(Cb);
                    CopyCompressedTargetBlocks(Cb, Entry.Img, W, H, Compressed.Block);
                    Entry.CopiedDestination = Entry.Img.ContentGeneration;
                    Entry.CopiedSources[Cb.Id] = Cb.Img.ContentGeneration;
                }
                Entry.Tex.Gx2Format = Fmt;
                Entry.Tex.ViewFormat = Compressed.Format;
                Entry.Tex.Levels = 1;
                Entry.Tex.Layers = 1;
                Entry.Tex.Compressed = true;
                Entry.Tex.Integer = Entry.Tex.Depth = false;
                Entry.Tex.CompleteStorage = true;
                Entry.Tex.Params.MinFilter = Entry.Tex.Params.MagFilter = VK_FILTER_LINEAR;
                Entry.Tex.Params.WrapS = Entry.Tex.Params.WrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                Entry.Tex.Params.MaxLevel = 0;
                Entry.Tex.Swizzle = Word4;
                BindUnit(Slot, &Entry.Tex);
                return true;
            }
            if (TextureViewMatches(Key, Data) && Cb.Img.Handle) {
                FlushPendingColorClear(Cb);
                Cb.Tex.Swizzle = Word4;
                BindUnit(Slot, &Cb.Tex);
                return true;
            }
            const bool Src32 = (Key[1] == 0x122u || Key[1] == 0x322u || Key[1] == 0x823u);
            const bool CompatColor = (Src32 && Dest32) || ((Key[1] & ~0x400u) == (Fmt & ~0x400u) &&
                                                           ((Key[1] & 0x3Fu) == 0x1Au || (Key[1] & 0x3Fu) == 0x19u));
            if (CompatColor && TextureViewMatches(Key, Data, true)) {
                FlushPendingColorClear(Cb);
                auto& View = S.ColorViews[{Cb.Id, Fmt, Word4}];
                if (!View.Id) {
                    View = Cb.Tex;
                    View.Id = S.NextObjectId++;
                    View.CachedView = VK_NULL_HANDLE;
                    View.CachedImageSerial = 0;
                    View.Gx2Format = Fmt;
                    View.ViewFormat = Compressed.Format;
                    View.Integer = Compressed.Integer;
                    View.Params = TexParams{};
                    View.Params.MinFilter = View.Params.MagFilter =
                        Compressed.Integer ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
                    View.Params.MaxLevel = 1000;
                    View.Swizzle = Word4;
                }
                BindUnit(Slot, &View);
                return true;
            }
        }
    }
    return false;
}

void ShutdownAliasStaging() {
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(AliasDetail::BlockStaging);
    AliasDetail::BlockStaging = {};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
