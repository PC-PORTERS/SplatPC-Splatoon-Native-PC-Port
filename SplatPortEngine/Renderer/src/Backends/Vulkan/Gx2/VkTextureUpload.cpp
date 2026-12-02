#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {
bool TryBindTargetTextureAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, TexTarget Target, uint32_t W,
                               uint32_t H, uint32_t Layers, uint32_t MipLevels, uint32_t Fmt, uint32_t Word4);
void UploadTextureStorageAndMips(TextureEntry& Entry, uint8_t* Mem, const uint8_t* Data, TexTarget Target, uint32_t Dim,
                                 uint32_t W, uint32_t H, uint32_t SurfaceLayers, uint32_t Layers, uint32_t MipLevels,
                                 uint32_t Fmt, uint32_t FirstSlice, uint32_t ImgPtr, uint32_t ImgSz);
} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

static bool CopyColorViewSlice(ColorTarget& Src, ::SplatPortEngine::Renderer::Vulkan::Image& Dst,
                               const VkImageCopy& Region) {
    ::SplatPortEngine::Renderer::Vulkan::Image Resized{};
    ::SplatPortEngine::Renderer::Vulkan::Image* Img = &Src.Img;
    if (Img->Desc.Width != Src.Width || Img->Desc.Height != Src.Height) {
        if (!::SplatPortEngine::Renderer::Vulkan::FormatSupports(Img->Desc.Format, VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                                                                       VK_FORMAT_FEATURE_BLIT_DST_BIT))
            return false;
        ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc{};
        Desc.Width = Src.Width;
        Desc.Height = Src.Height;
        Desc.Format = Img->Desc.Format;
        Desc.Usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!::SplatPortEngine::Renderer::Vulkan::CreateImage(Resized, Desc)) return false;
        ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirty();
        VkImageBlit Blit{};
        Blit.srcSubresource = Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        Blit.srcOffsets[1] = {int32_t(Img->Desc.Width), int32_t(Img->Desc.Height), 1};
        Blit.dstOffsets[1] = {int32_t(Src.Width), int32_t(Src.Height), 1};
        vkCmdBlitImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), Img->Handle, VK_IMAGE_LAYOUT_GENERAL,
                       Resized.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Blit, VK_FILTER_NEAREST);
        ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(Resized);
        ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirty();
        Img = &Resized;
    }
    vkCmdCopyImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), Img->Handle, VK_IMAGE_LAYOUT_GENERAL,
                   Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    if (Resized.Handle) ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Resized);
    return true;
}

static TextureEntry& LookupOrCreateTexEntry(uint8_t* Mem, const uint8_t* Data, uint32_t Slot) {
    auto& S = Internal::State();
    auto& Cached = S.TextureEntries[Slot];
    if (Cached.Entry && Cached.Mem == Mem && std::memcmp(Cached.Layout.data(), Data, Cached.Layout.size()) == 0) {
        Cached.Entry->Tex.OwnerEntry = Cached.Entry;
        return *Cached.Entry;
    }
    TextureEntryIndexKey IdxKey{Mem};
    std::memcpy(IdxKey.Layout.data(), Data, IdxKey.Layout.size());
    auto [It, Inserted] = S.TextureEntryIndex.try_emplace(IdxKey, nullptr);
    if (Inserted) {
        ++Internal::Counters().TextureEntrySearches;
        It->second = &S.TexMap[Internal::BuildTextureImageKey(Mem, Data)];
    }
    Cached = {Mem, IdxKey.Layout, It->second};
    if (!Cached.Entry->Tex.Id) Cached.Entry->Tex.Id = S.NextObjectId++;
    Cached.Entry->Tex.OwnerEntry = Cached.Entry;
    return *Cached.Entry;
}

void UploadTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor) {
    PerfScope Scope(PerfSlot::Texture);
    auto& S = Internal::State();
    if (!TexAddr || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || Slot >= S.BoundTextures.size()) return;
    const auto* Data = Descriptor ? Descriptor : (Mem + TexAddr);
    if (Internal::HasPendingStreamouts()) {
        Internal::FlushStreamoutsIfOverlaps(Mem, Internal::ReadDescriptorWord(Data, SurfaceOffset::Image),
                                            Internal::ReadDescriptorWord(Data, SurfaceOffset::ImageSize));
        Internal::FlushStreamoutsIfOverlaps(Mem, Internal::ReadDescriptorWord(Data, SurfaceOffset::Mipmaps),
                                            Internal::ReadDescriptorWord(Data, SurfaceOffset::MipmapSize));
    }
    S.BoundAliasMemoEntries[Slot] = {};
    S.BoundTextures[Slot].Address = TexAddr;
    std::memcpy(S.BoundTextures[Slot].Descriptor.data(), Data, SurfaceOffset::SizeOf + 0x28);
    uint32_t Word4 = Internal::ReadDescriptorWord(Data, 0x90u);
    if (Word4 == 0u) {
        const uint32_t Comp = Internal::ReadDescriptorWord(Data, TextureOffset::CompMap);
        const uint32_t Encoded = Comp ? Comp : 0x00010203u;
        Word4 = 0x8000u;
        for (unsigned C = 0; C < 4u; ++C) Word4 |= ((Encoded >> (24u - C * 8u)) & 7u) << (16u + C * 3u);
    }
    ExtractTextureRegisters(S.Regs.data(), Data, Slot);

    auto& Entry = LookupOrCreateTexEntry(Mem, Data, Slot);
    const uint32_t W = Internal::ReadDescriptorWord(Data, SurfaceOffset::Width);
    const uint32_t RawH = Internal::ReadDescriptorWord(Data, SurfaceOffset::Height);
    const uint32_t Fmt = Internal::ReadDescriptorWord(Data, SurfaceOffset::Format);
    const uint32_t ImgPtr = Internal::ReadDescriptorWord(Data, SurfaceOffset::Image);
    const uint32_t ImgSz = Internal::ReadDescriptorWord(Data, SurfaceOffset::ImageSize);
    const uint32_t Dim = Internal::ReadDescriptorWord(Data, SurfaceOffset::Dim);
    const TexTarget Target = (Dim == 0u)   ? TexTarget::Texture1D
                             : (Dim == 3u) ? TexTarget::TextureCubeArray
                             : (Dim == 5u) ? TexTarget::Texture2DArray
                             : (Dim == 2u) ? TexTarget::Texture3D
                                           : TexTarget::Texture2D;
    const uint32_t H = (Target == TexTarget::Texture1D) ? 1u : RawH;
    const uint32_t SurfaceLayers = std::max(1u, Internal::ReadDescriptorWord(Data, SurfaceOffset::Depth));
    const uint32_t FirstSlice =
        std::min(SurfaceLayers - 1u, Internal::ReadDescriptorWord(Data, TextureOffset::ViewFirstSlice));
    const uint32_t Remaining = SurfaceLayers - FirstSlice;
    uint32_t Layers = 1u;
    if (Target == TexTarget::Texture3D) {
        Layers = SurfaceLayers;
    } else if (Target != TexTarget::Texture2D && Target != TexTarget::Texture1D) {
        Layers = std::max(1u, Internal::ReadDescriptorWord(Data, TextureOffset::ViewNumSlices));
        if (Target == TexTarget::TextureCubeArray && Layers < 6u && Remaining >= 6u) Layers = 6u;
        Layers = std::min(Remaining, Layers);
    }
    const uint32_t MipLevels =
        std::min(14u, std::max(1u, Internal::ReadDescriptorWord(Data, SurfaceOffset::MipLevels)));
    if (!W || !H) {
        S.Units[Slot].fill(nullptr);
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteTexUploadSkip("zero_dim", TexAddr, Slot, Fmt, Dim, W, H);
        return;
    }

    if (Entry.Created && Entry.Tex.Target != Target) {
        ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Entry.Img);
        Entry.Created = Entry.HashValid = false;
        Entry.ImageAddr = 0u;
        Entry.Tex.ImagePtr = nullptr;
        Entry.Tex.CompleteStorage = false;
    }
    Entry.Created = true;
    Entry.Tex.Target = Target;

    const uint64_t EffDepthRev = S.EffectiveDepthRevision();
    const uint64_t EffColorRev = S.EffectiveColorRevision();
    if (Entry.HashValid && !Entry.Verify && Entry.Img.Handle && Entry.DepthRevision == EffDepthRev &&
        Entry.NoDepthAlias && Entry.ColorRevision == EffColorRev && Entry.NoColorAlias && Entry.ImageAddr == ImgPtr &&
        Entry.ImageSize == ImgSz && Entry.Width == W && Entry.Height == H && Entry.Layers == Layers &&
        Entry.Format == Fmt && Entry.MipLevels == MipLevels) {
        Entry.Tex.Swizzle = Word4;
        Internal::BindUnit(Slot, &Entry.Tex);
        return;
    }

    if (Internal::TryBindTargetTextureAlias(Entry, Slot, Data, Target, W, H, Layers, MipLevels, Fmt, Word4)) return;

    bool Upload = !Entry.Img.Handle || Entry.ImageAddr != ImgPtr || Entry.ImageSize != ImgSz || Entry.Width != W ||
                  Entry.Height != H || Entry.Layers != Layers || Entry.Format != Fmt || Entry.MipLevels != MipLevels;
    if (ImgPtr && (Upload || !Entry.HashValid || Entry.Verify)) {
        const uint64_t Written = Internal::TextureWriteGeneration(Mem, Data);
        if (!Upload && Entry.HashValid && Written != WriteUntracked && Written <= Entry.Written) {
            Entry.Verify = false;
        } else {
            uint64_t Hash = 0;
            const bool Valid = Internal::TextureContentHash(Mem, Data, Hash);
            Upload = Upload || !Entry.HashValid || !Valid || Hash != Entry.ContentHash;
            Entry.ContentHash = Hash;
            Entry.HashValid = Valid;
            Entry.Verify = !Valid;
            Entry.Written = (Written == WriteUntracked) ? 0 : Written;
        }
    }

    if (ImgPtr && Upload) {
        ++Internal::Counters().TextureUploads;
        Entry.ImageAddr = ImgPtr;
        Entry.ImageSize = ImgSz;
        Entry.Width = W;
        Entry.Height = H;
        Entry.Layers = Layers;
        Entry.Format = Fmt;
        Entry.MipLevels = MipLevels;
        Internal::UploadTextureStorageAndMips(Entry, Mem, Data, Target, Dim, W, H, SurfaceLayers, Layers, MipLevels,
                                              Fmt, FirstSlice, ImgPtr, ImgSz);
    } else if (!ImgPtr && !Entry.Img.Handle) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteTexUploadSkip("no_imgptr", TexAddr, Slot, Fmt, Dim, W, H);
    }

    if (Target != TexTarget::Texture2D && Target != TexTarget::Texture1D && Entry.Img.Handle && !Entry.NoColorAlias) {
        const uint32_t Pitch = Internal::ReadDescriptorWord(Data, SurfaceOffset::Pitch);
        ColorImageKey Low{};
        Low[0] = ImgPtr;
        if (Entry.CopiedDestination != Entry.Img.ContentGeneration) {
            Entry.CopiedSources.clear();
            Entry.AliasSliceColors.clear();
            Entry.CopiedDestination = Entry.Img.ContentGeneration;
        }
        bool Copied = false;
        for (auto It = S.CbMap.lower_bound(Low); It != S.CbMap.end() && It->first[0] == ImgPtr; ++It) {
            const auto& Key = It->first;
            const uint32_t LayerLim = (Dim == 2u) ? std::max(1u, Layers >> Key[5]) : Layers;
            const bool FmtMatch = (Key[1] == Fmt) || ((Key[1] & ~0x400u) == (Fmt & ~0x400u) &&
                                                      ((Key[1] & 0x3Fu) == 0x1Au || (Key[1] & 0x3Fu) == 0x19u));
            if (!FmtMatch || Key[2] != W || Key[3] != H || Key[4] != Pitch || Key[5] >= MipLevels ||
                Key[6] < FirstSlice || Key[6] - FirstSlice >= LayerLim || std::max(1u, Key[7]) != 1u) {
                continue;
            }
            auto& Cb = const_cast<ColorTarget&>(It->second);
            Internal::FlushPendingColorClear(Cb);
            if (Entry.Img.Desc.Type != VK_IMAGE_TYPE_3D && Key[5] == 0u) {
                const uint32_t SliceIdx = Key[6] - FirstSlice;
                if (SliceIdx >= Entry.AliasSliceColors.size()) Entry.AliasSliceColors.resize(SliceIdx + 1u, nullptr);
                Entry.AliasSliceColors[SliceIdx] = &Cb;
            }
            // Once an earlier view mutates the destination, later overlapping views must re-restore their bytes.
            const auto PrevIt = Entry.CopiedSources.find(Cb.Id);
            if (!Copied && PrevIt != Entry.CopiedSources.end() && PrevIt->second == Cb.Img.ContentGeneration) continue;
            Internal::EndRendering();
            ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirty();
            const bool Is3d = (Entry.Img.Desc.Type == VK_IMAGE_TYPE_3D);
            VkImageCopy Region{};
            Region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            Region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, Key[5], Is3d ? 0u : (Key[6] - FirstSlice), 1};
            Region.dstOffset = {0, 0, Is3d ? int32_t(Key[6] - FirstSlice) : 0};
            Region.extent = {std::min(Cb.Width, std::max(1u, W >> Key[5])),
                             std::min(Cb.Height, std::max(1u, H >> Key[5])), 1};
            if (CopyColorViewSlice(Cb, Entry.Img, Region)) {
                ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(Entry.Img);
                Entry.CopiedDestination = Entry.Img.ContentGeneration;
                Entry.CopiedSources[Cb.Id] = Cb.Img.ContentGeneration;
                Copied = true;
            }
        }
    }
    if (!Entry.Img.Handle || !Entry.Tex.ImagePtr || !Entry.Tex.CompleteStorage) {
        S.Units[Slot].fill(nullptr);
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteTexUploadSkip("incomplete", TexAddr, Slot, Fmt, Dim, W, H);
        return;
    }
    Entry.Tex.Swizzle = Word4;
    Internal::BindUnit(Slot, &Entry.Tex);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
