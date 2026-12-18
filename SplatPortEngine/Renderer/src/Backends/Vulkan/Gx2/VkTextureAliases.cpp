#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

bool CopyColorViewSlice(ColorTarget& Src, ::SplatPortEngine::Renderer::Vulkan::Image& Dst, const VkImageCopy& Region) {
    ::SplatPortEngine::Renderer::Vulkan::Image Resized{};
    ::SplatPortEngine::Renderer::Vulkan::Image* Img = &Src.Img;
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Src.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                          VK_ACCESS_2_TRANSFER_READ_BIT);
    if (Img->Desc.Width != Src.Width || Img->Desc.Height != Src.Height) {
        if (!::SplatPortEngine::Renderer::Vulkan::FormatSupports(Img->Desc.Format, VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                                                                       VK_FORMAT_FEATURE_BLIT_DST_BIT))
            return false;
        const ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc{VK_IMAGE_TYPE_2D,
                                                                  Img->Desc.Format,
                                                                  Src.Width,
                                                                  Src.Height,
                                                                  1,
                                                                  1,
                                                                  1,
                                                                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                                                      VK_IMAGE_USAGE_TRANSFER_DST_BIT};
        if (!::SplatPortEngine::Renderer::Vulkan::CreateImage(Resized, Desc)) return false;
        ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Resized, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                               VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
        VkImageBlit Blit{};
        Blit.srcSubresource = Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        Blit.srcOffsets[1] = {int32_t(Img->Desc.Width), int32_t(Img->Desc.Height), 1};
        Blit.dstOffsets[1] = {int32_t(Src.Width), int32_t(Src.Height), 1};
        vkCmdBlitImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), Img->Handle, VK_IMAGE_LAYOUT_GENERAL,
                       Resized.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Blit, VK_FILTER_NEAREST);
        ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Resized);
        ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Resized, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                              VK_ACCESS_2_TRANSFER_READ_BIT);
        Img = &Resized;
    }
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Dst, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
    vkCmdCopyImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), Img->Handle, VK_IMAGE_LAYOUT_GENERAL,
                   Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    if (Resized.Handle) ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Resized);
    return true;
}

static bool TextureViewMatches(const ColorImageKey& Key, const uint8_t* Data, bool SizeFormatOnly = false) {
    const uint32_t Fmt = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Format);
    return Key[0] == ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Image) &&
           (SizeFormatOnly || Key[1] == Fmt) &&
           Key[2] == ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Width) &&
           Key[3] == ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Height) &&
           Key[4] == ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Pitch) &&
           Key[5] == ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewMip) &&
           Key[6] == ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewFirstSlice) &&
           std::max(1u, Key[7]) ==
               std::max(1u, ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewNumSlices)) &&
           Key[8] == ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Aa);
}

bool TryBindDepthArrayAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, uint32_t ImgPtr,
                            uint32_t FirstSlice, uint32_t W, uint32_t H, uint32_t Layers, uint32_t MipLevels,
                            uint32_t Fmt, uint32_t Word4);

bool TryBindTargetTextureAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, TexTarget Target, uint32_t W,
                               uint32_t H, uint32_t Layers, uint32_t MipLevels, uint32_t Fmt, uint32_t Word4) {
    auto& S = State();
    Entry.AliasWatches.clear();
    Entry.AliasWatchesValid = false;
    Entry.DirectAlias = DirectAliasKind::None;
    Entry.DirectColorTarget = nullptr;
    Entry.DirectDepthTarget = nullptr;
    Entry.DirectAliasTex = nullptr;
    const uint32_t ImgPtr = ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Image);
    const uint32_t FirstSlice = ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewFirstSlice);
    const uint64_t EffDepthRev = S.EffectiveDepthRevision();
    const DepthAddrBucket* DBucket =
        (Entry.DepthRevision == EffDepthRev && Entry.NoDepthAlias) ? nullptr : S.FindDepthBucket(ImgPtr);
    const bool HasDepthAlias = (DBucket != nullptr);
    Entry.NoDepthAlias = !HasDepthAlias;
    Entry.DepthRevision = EffDepthRev;
    Entry.DepthBucketRev = DBucket ? DBucket->Revision : 0u;
    Entry.AliasImageAddr = ImgPtr;

    const ColorAddrBucket* CBucket = nullptr;
    bool CBucketLookedUp = false;
    auto GetColorBucket = [&]() -> const ColorAddrBucket* {
        if (!CBucketLookedUp) {
            CBucket = S.FindColorBucket(ImgPtr);
            CBucketLookedUp = true;
        }
        return CBucket;
    };

    if ((Target == TexTarget::Texture2D || (Target == TexTarget::Texture2DArray && Layers == 1u)) && HasDepthAlias) {
        const ColorAddrBucket* PairColorBucket = GetColorBucket();
        for (const auto* Pair : DBucket->Entries) {
            if (!TextureViewMatches(Pair->first, Data)) continue;
            auto& D = const_cast<DepthTarget&>(Pair->second);
            FlushPendingDepthClear(D);
            bool PairedColor = false;
            if (PairColorBucket) {
                for (const auto* CPair : PairColorBucket->Entries) {
                    if (CPair->first == Pair->first) {
                        PairedColor = true;
                        WatchAliasColorTarget(Entry, CPair->second);
                        if (CPair->second.Img.ContentGeneration > D.Img.ContentGeneration) {
                            PairedColor = true;
                            goto SkipDepthCandidate;
                        }
                        break;
                    }
                }
            }
            {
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
                WatchAliasDepthTarget(Entry, D);
                Entry.AliasWatchesValid = true;
                if (!PairedColor) {
                    Entry.DirectAlias = DirectAliasKind::Depth;
                    Entry.DirectDepthTarget = &D;
                    Entry.DirectAliasTex = Sampled;
                    Entry.DirectAliasSwizzle = Word4;
                }
                return true;
            }
        SkipDepthCandidate:;
        }
    }

    if (Target == TexTarget::Texture2DArray && HasDepthAlias &&
        TryBindDepthArrayAlias(Entry, Slot, Data, ImgPtr, FirstSlice, W, H, Layers, MipLevels, Fmt, Word4)) {
        return true;
    }

    const uint64_t EffColorRev = S.EffectiveColorRevision();
    const ColorAddrBucket* ColorBucket =
        (Entry.ColorRevision == EffColorRev && Entry.NoColorAlias) ? nullptr : GetColorBucket();
    const bool HasColorAlias = (ColorBucket != nullptr);
    Entry.NoColorAlias = !HasColorAlias;
    Entry.ColorRevision = EffColorRev;
    Entry.ColorBucketRev = ColorBucket ? ColorBucket->Revision : 0u;

    if (HasColorAlias && TryBindCompressedColorAlias(Entry, Slot, Data, Target, W, H, Layers, MipLevels, Fmt, Word4)) {
        return true;
    }

    if (Target == TexTarget::Texture2D && HasColorAlias) {
        const auto Compressed = GetVkFormat(Fmt);
        const bool Dest32 = (Fmt == 0x122u || Fmt == 0x322u || Fmt == 0x823u);
        for (const auto* Pair : ColorBucket->Entries) {
            const auto& Key = Pair->first;
            auto& Cb = const_cast<ColorTarget&>(Pair->second);
            if (TextureViewMatches(Key, Data) && Cb.Img.Handle) {
                FlushPendingColorClear(Cb);
                Cb.Tex.Swizzle = Word4;
                BindUnit(Slot, &Cb.Tex);
                WatchAliasColorTarget(Entry, Cb);
                Entry.AliasWatchesValid = true;
                Entry.DirectAlias = DirectAliasKind::Color;
                Entry.DirectColorTarget = &Cb;
                Entry.DirectAliasTex = &Cb.Tex;
                Entry.DirectAliasSwizzle = Word4;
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
                WatchAliasColorTarget(Entry, Cb);
                Entry.AliasWatchesValid = true;
                Entry.DirectAlias = DirectAliasKind::Color;
                Entry.DirectColorTarget = &Cb;
                Entry.DirectAliasTex = &View;
                Entry.DirectAliasSwizzle = Word4;
                return true;
            }
        }
    }
    return false;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
