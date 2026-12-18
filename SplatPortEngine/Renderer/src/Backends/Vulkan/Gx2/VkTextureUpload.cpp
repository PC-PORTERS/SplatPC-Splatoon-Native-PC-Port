#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkTextureLookup.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {
bool CopyColorViewSlice(ColorTarget& Src, ::SplatPortEngine::Renderer::Vulkan::Image& Dst, const VkImageCopy& Region);
void BuildColorAliasCopyRegion(const ColorTarget& Cb, const ::SplatPortEngine::Renderer::Vulkan::Image& Dst, uint32_t W,
                               uint32_t H, uint32_t Mip, uint32_t DstSlice, bool HasPrevGen, uint64_t PrevGen,
                               bool ForceFull, VkImageCopy& OutRegion, bool& OutSkipCopy);
bool TryBindTargetTextureAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, TexTarget Target, uint32_t W,
                               uint32_t H, uint32_t Layers, uint32_t MipLevels, uint32_t Fmt, uint32_t Word4);
void UploadTextureStorageAndMips(TextureEntry& Entry, uint8_t* Mem, const uint8_t* Data, TexTarget Target, uint32_t Dim,
                                 uint32_t W, uint32_t H, uint32_t SurfaceLayers, uint32_t Layers, uint32_t MipLevels,
                                 uint32_t Fmt, uint32_t FirstSlice, uint32_t ImgPtr, uint32_t ImgSz);
} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void UploadTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Texture);
    auto& S = Internal::State();
    if (!TexAddr || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || Slot >= S.BoundTextures.size()) return;
    const auto* Data = Descriptor ? Descriptor : (Mem + TexAddr);
    const bool SameBoundDesc =
        (S.BoundTextures[Slot].Address == TexAddr &&
         std::memcmp(S.BoundTextures[Slot].Descriptor.data(), Data, Renderer::Gx2::SurfaceOffset::SizeOf + 0x28) == 0);
    if (auto* Entry = SameBoundDesc ? S.TextureEntries[Slot] : nullptr;
        Entry && Internal::TryBindCachedTexEntry(S, Slot, Data, *Entry, std::nullopt)) {
        return;
    }
    S.BoundAliasMemoEntries[Slot] = {};
    if (!SameBoundDesc) {
        S.BoundTextures[Slot].Address = TexAddr;
        std::memcpy(S.BoundTextures[Slot].Descriptor.data(), Data, Renderer::Gx2::SurfaceOffset::SizeOf + 0x28);
    }
    auto& Entry = (SameBoundDesc && S.TextureEntries[Slot])
                      ? *S.TextureEntries[Slot]
                      : Internal::LookupOrCreateTexEntry(Mem, Data, Slot, TexAddr, Descriptor != nullptr);
    bool MetaValid = false;
    Internal::SyncSlotTexRegs(S, Slot, Data, Entry, MetaValid);
    const uint32_t Word4 = MetaValid ? Entry.CachedWord4 : Internal::ComputeTexWord4(Data);
    Internal::PopulateTexEntryMeta(S, Slot, Data, Word4, Entry, MetaValid);
    if (Internal::TryBindCachedTexEntry(S, Slot, Data, Entry, Word4)) return;
    if (Internal::HasPendingStreamouts()) {
        Internal::FlushStreamoutsIfOverlaps(
            Mem, Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Image),
            Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::ImageSize));
        Internal::FlushStreamoutsIfOverlaps(
            Mem, Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Mipmaps),
            Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::MipmapSize));
    }
    const uint32_t W = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Width);
    const uint32_t RawH = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Height);
    const uint32_t Fmt = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Format);
    const uint32_t ImgPtr = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Image);
    const uint32_t ImgSz = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::ImageSize);
    const uint32_t Dim = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Dim);
    const TexTarget Target = (Dim == 0u)   ? TexTarget::Texture1D
                             : (Dim == 3u) ? TexTarget::TextureCubeArray
                             : (Dim == 5u) ? TexTarget::Texture2DArray
                             : (Dim == 2u) ? TexTarget::Texture3D
                                           : TexTarget::Texture2D;
    const uint32_t H = (Target == TexTarget::Texture1D) ? 1u : RawH;
    const uint32_t SurfaceLayers =
        std::max(1u, Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Depth));
    const uint32_t FirstSlice =
        std::min(SurfaceLayers - 1u, Internal::ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewFirstSlice));
    const uint32_t Remaining = SurfaceLayers - FirstSlice;
    uint32_t Layers = 1u;
    if (Target == TexTarget::Texture3D) {
        Layers = SurfaceLayers;
    } else if (Target != TexTarget::Texture2D && Target != TexTarget::Texture1D) {
        Layers = std::max(1u, Internal::ReadDescriptorWord(Data, Renderer::Gx2::TextureOffset::ViewNumSlices));
        if (Target == TexTarget::TextureCubeArray && Layers < 6u && Remaining >= 6u) Layers = 6u;
        Layers = std::min(Remaining, Layers);
    }
    const uint32_t MipLevels =
        std::min(14u, std::max(1u, Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::MipLevels)));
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
    if (Entry.HashValid && !Internal::IsTextureVerifyDirty(S, Entry, Data) && Entry.Img.Handle &&
        Entry.DepthRevision == EffDepthRev && Entry.NoDepthAlias && Entry.ColorRevision == EffColorRev &&
        Entry.NoColorAlias && Entry.ImageAddr == ImgPtr && Entry.ImageSize == ImgSz && Entry.Width == W &&
        Entry.Height == H && Entry.Layers == Layers && Entry.Format == Fmt && Entry.MipLevels == MipLevels) {
        Entry.Tex.Swizzle = Word4;
        Internal::BindUnit(Slot, &Entry.Tex);
        return;
    }

    if (Internal::TryBindTargetTextureAlias(Entry, Slot, Data, Target, W, H, Layers, MipLevels, Fmt, Word4)) return;

    const uint32_t MipPtr = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Mipmaps);
    const uint32_t MipSz = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::MipmapSize);
    bool Upload = !Entry.Img.Handle || Entry.ImageAddr != ImgPtr || Entry.ImageSize != ImgSz || Entry.Width != W ||
                  Entry.Height != H || Entry.Layers != Layers || Entry.Format != Fmt || Entry.MipLevels != MipLevels;
    const bool VerifyDirty = Internal::IsTextureVerifyDirty(S, Entry, Data);
    if (ImgPtr && (Upload || !Entry.HashValid || VerifyDirty)) {
        const uint64_t Written = Internal::TextureWriteGeneration(Mem, Data);
        if (!Upload && Entry.HashValid && Written != Renderer::Gx2::WriteUntracked && Written <= Entry.Written) {
            Entry.Verify = false;
        } else {
            const uint64_t GuestSeq = Renderer::Gx2::GuestWriteSequence();
            const uint64_t GuestGen = Internal::TextureRegionGuestWriteGen(ImgPtr, ImgSz, MipPtr, MipSz);
            uint64_t Hash = 0;
            const bool Valid = Internal::TextureContentHash(Mem, Data, Hash);
            Upload = Upload || !Entry.HashValid || !Valid || Hash != Entry.ContentHash;
            Entry.ContentHash = Hash;
            Entry.HashValid = Valid;
            Entry.Verify = !Valid;
            Entry.Written = (Written == Renderer::Gx2::WriteUntracked) ? 0 : Written;
            Entry.GuestWriteTracked =
                Valid && Written == Renderer::Gx2::WriteUntracked && Renderer::Gx2::GuestWriteTrackingEnabled();
            Entry.GuestWriteSeq = Entry.GuestWriteTracked ? GuestSeq : 0u;
            Entry.GuestWriteGen = Entry.GuestWriteTracked ? GuestGen : 0u;
        }
        if (!Entry.Verify) {
            Entry.MipAddr = MipPtr;
            Entry.MipSize = MipSz;
            Entry.InvalidateStamp = Internal::TextureRegionInvalidateStamp(ImgPtr, ImgSz, MipPtr, MipSz);
            Entry.InvalidateGen = S.TexInvalidationGen;
        }
    }

    if (ImgPtr && Upload) {
        ++S.TextureGen[Slot < 32u ? 1u : 0u];
        ++Internal::Counters().TextureUploads;
        Entry.ImageAddr = ImgPtr;
        Entry.ImageSize = ImgSz;
        Entry.MipAddr = MipPtr;
        Entry.MipSize = MipSz;
        Entry.Width = W;
        Entry.Height = H;
        Entry.Layers = Layers;
        Entry.Format = Fmt;
        Entry.MipLevels = MipLevels;
        Entry.InvalidateStamp = Internal::TextureRegionInvalidateStamp(ImgPtr, ImgSz, MipPtr, MipSz);
        Entry.InvalidateGen = S.TexInvalidationGen;
        Internal::UploadTextureStorageAndMips(Entry, Mem, Data, Target, Dim, W, H, SurfaceLayers, Layers, MipLevels,
                                              Fmt, FirstSlice, ImgPtr, ImgSz);
    } else if (!ImgPtr && !Entry.Img.Handle) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteTexUploadSkip("no_imgptr", TexAddr, Slot, Fmt, Dim, W, H);
    }

    if (Target != TexTarget::Texture2D && Target != TexTarget::Texture1D && Entry.Img.Handle && !Entry.NoColorAlias) {
        const auto* CBucket = S.FindColorBucket(ImgPtr);
        const auto* DBucket = S.FindDepthBucket(ImgPtr);
        Entry.AliasImageAddr = ImgPtr;
        Entry.ColorBucketRev = CBucket ? CBucket->Revision : 0u;
        Entry.DepthBucketRev = DBucket ? DBucket->Revision : 0u;
        if (CBucket) {
            const uint32_t Pitch = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Pitch);
            if (Entry.CopiedDestination != Entry.Img.ContentGeneration) {
                Entry.CopiedSources.clear();
                Entry.AliasSliceColors.clear();
                Entry.CopiedDestination = Entry.Img.ContentGeneration;
            }
            static thread_local std::vector<uint32_t> DirtySubresources;
            DirtySubresources.clear();
            for (const auto* Pair : CBucket->Entries) {
                const auto& Key = Pair->first;
                const uint32_t LayerLim = (Dim == 2u) ? std::max(1u, Layers >> Key[5]) : Layers;
                const bool FmtMatch = (Key[1] == Fmt) || ((Key[1] & ~0x400u) == (Fmt & ~0x400u) &&
                                                          ((Key[1] & 0x3Fu) == 0x1Au || (Key[1] & 0x3Fu) == 0x19u));
                if (!FmtMatch || Key[2] != W || Key[3] != H || Key[4] != Pitch || Key[5] >= MipLevels ||
                    Key[6] < FirstSlice || Key[6] - FirstSlice >= LayerLim || std::max(1u, Key[7]) != 1u) {
                    continue;
                }
                auto& Cb = const_cast<ColorTarget&>(Pair->second);
                Internal::FlushPendingColorClear(Cb);
                Internal::WatchAliasColorTarget(Entry, Cb);
                const uint32_t DstSlice = Key[6] - FirstSlice;
                if (Entry.Img.Desc.Type != VK_IMAGE_TYPE_3D && Key[5] == 0u) {
                    if (DstSlice >= Entry.AliasSliceColors.size())
                        Entry.AliasSliceColors.resize(DstSlice + 1u, nullptr);
                    Entry.AliasSliceColors[DstSlice] = &Cb;
                }
                const uint32_t SubKey = (Key[5] << 16u) | (DstSlice & 0xFFFFu);
                const bool OverlapSub =
                    std::find(DirtySubresources.begin(), DirtySubresources.end(), SubKey) != DirtySubresources.end();
                const auto PrevIt = Entry.CopiedSources.find(Cb.Id);
                const bool HasPrev = (PrevIt != Entry.CopiedSources.end());
                if (!OverlapSub && HasPrev && PrevIt->second == Cb.Img.ContentGeneration) continue;
                DirtySubresources.push_back(SubKey);

                VkImageCopy Region{};
                bool SkipCopy = false;
                Internal::BuildColorAliasCopyRegion(Cb, Entry.Img, W, H, Key[5], DstSlice, HasPrev,
                                                    HasPrev ? PrevIt->second : 0u, OverlapSub, Region, SkipCopy);
                if (SkipCopy) {
                    Entry.CopiedSources[Cb.Id] = Cb.Img.ContentGeneration;
                    Internal::WatchAliasColorTarget(Entry, Cb);
                    continue;
                }
                Internal::EndRendering();
                if (Internal::CopyColorViewSlice(Cb, Entry.Img, Region)) {
                    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Entry.Img);
                    Entry.CopiedDestination = Entry.Img.ContentGeneration;
                    Entry.CopiedSources[Cb.Id] = Cb.Img.ContentGeneration;
                    Internal::WatchAliasColorTarget(Entry, Cb);
                }
            }
        }
        Entry.AliasWatchesValid = true;
    } else if (Entry.Img.Handle) {
        Entry.AliasWatchesValid = true;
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
