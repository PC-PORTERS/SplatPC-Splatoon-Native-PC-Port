#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

template <class Map, class Target> static std::vector<Target*> FindViewsByImage(Map& M, uint32_t ImageAddr) {
    std::vector<Target*> Out;
    ColorImageKey First{};
    First[0] = ImageAddr;
    for (auto It = M.lower_bound(First); It != M.end() && It->first[0] == ImageAddr; ++It) {
        Out.push_back(const_cast<Target*>(&It->second));
    }
    return Out;
}

std::vector<ColorTarget*> FindColorViews(uint32_t ImageAddr) {
    return FindViewsByImage<std::map<ColorImageKey, ColorTarget>, ColorTarget>(State().CbMap, ImageAddr);
}

std::vector<DepthTarget*> FindDepthViews(uint32_t ImageAddr) {
    return FindViewsByImage<std::map<ColorImageKey, DepthTarget>, DepthTarget>(State().DepthMap, ImageAddr);
}

void BindUnit(uint32_t Unit, TexObject* Obj) {
    auto& S = State();
    if (Unit < S.Units.size() && Obj) {
        const size_t T = static_cast<size_t>(Obj->Target);
        auto& Slot = S.Units[Unit][T];
        const VkImage Img = Obj->ImagePtr ? Obj->ImagePtr->Handle : VK_NULL_HANDLE;
        if (Slot != Obj || S.UnitSwizzles[Unit][T] != Obj->Swizzle || S.UnitImages[Unit][T] != Img) {
            Slot = Obj;
            S.UnitSwizzles[Unit][T] = Obj->Swizzle;
            S.UnitImages[Unit][T] = Img;
            ++S.TextureGen[Unit < 32u ? 1u : 0u];
        }
    }
}

static uint64_t DenseLargeCompressedHash(const uint8_t* Ptr, uint32_t Bytes) {
    if (Bytes <= (512u << 10)) return Utils::HashBytes(Ptr, Bytes);
    uint64_t H = Utils::HashBytes(Ptr, 64u) ^ Utils::HashBytes(Ptr + Bytes - 64u, 64u);
    for (uint32_t Off = 0u; Off + 8u <= Bytes; Off += 1024u) {
        uint64_t W = 0u;
        std::memcpy(&W, Ptr + Off, 8u);
        H = Utils::Avalanche64(H ^ W ^ Off);
    }
    return H ^ Bytes;
}

bool TextureContentHash(uint8_t* Mem, const uint8_t* Data, uint64_t& OutHash) {
    PerfScope Scope(PerfSlot::TexHash);
    ++Counters().TextureHashes;
    const uint64_t Total = uint64_t(ReadDescriptorWord(Data, SurfaceOffset::ImageSize)) +
                           ReadDescriptorWord(Data, SurfaceOffset::MipmapSize);
    RecordPerfBytes(PerfBytes::TexHash, Total);
    const bool Compressed = GetVkFormat(ReadDescriptorWord(Data, SurfaceOffset::Format)).Compressed;
    uint64_t H0 = Utils::XxHash64InitLane0;
    uint64_t H1 = Utils::XxHash64Prime2;
    for (uint32_t Offset : {SurfaceOffset::ImageSize, SurfaceOffset::MipmapSize}) {
        const uint32_t Bytes = ReadDescriptorWord(Data, Offset);
        const uint32_t Addr = ReadDescriptorWord(Data, Offset + 4u);
        if (!Bytes) continue;
        if (!Addr || !MemoryAccessible(Mem, Addr, Bytes)) return false;
        H0 ^= (Compressed && Bytes > (512u << 10)) ? DenseLargeCompressedHash(Mem + Addr, Bytes)
                                                   : Utils::HashBytes(Mem + Addr, Bytes);
        H1 = (H1 ^ H0) * Utils::XxHash64Prime1;
    }
    OutHash = H0 ^ (H1 >> 31);
    return true;
}

uint64_t TextureWriteGeneration(uint8_t* Mem, const uint8_t* Data) {
    uint64_t Newest = 0;
    for (uint32_t Offset : {SurfaceOffset::ImageSize, SurfaceOffset::MipmapSize}) {
        const uint32_t Bytes = ReadDescriptorWord(Data, Offset);
        const uint32_t Addr = ReadDescriptorWord(Data, Offset + 4u);
        if (!Bytes) continue;
        if (!Addr || !MemoryAccessible(Mem, Addr, Bytes)) return WriteUntracked;
        const uint64_t Gen = WriteGeneration(Mem, Addr, Bytes);
        if (Gen == WriteUntracked) return Gen;
        Newest = std::max(Newest, Gen);
    }
    return Newest;
}

bool EnsureTextureStorage(TextureEntry& Entry, TexTarget Target, VkFormat Format, uint32_t W, uint32_t H,
                          uint32_t Layers, uint32_t Levels, bool DepthFormat) {
    const VkImageType Type = (Target == TexTarget::Texture3D)   ? VK_IMAGE_TYPE_3D
                             : (Target == TexTarget::Texture1D) ? VK_IMAGE_TYPE_1D
                                                                : VK_IMAGE_TYPE_2D;
    const auto& D = Entry.Img.Desc;
    const bool CubeWant = (Target == TexTarget::TextureCubeArray);
    if (Entry.Img.Handle && D.Format == Format && D.Width == W && D.Height == H && D.Levels == Levels &&
        ((Type == VK_IMAGE_TYPE_3D) ? (D.Depth == Layers) : (D.Layers == Layers)) && D.Type == Type &&
        ((D.Flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) != 0u) == CubeWant) {
        return true;
    }
    if (Entry.Img.Handle) ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Entry.Img);
    ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc{};
    Desc.Type = Type;
    Desc.Format = Format;
    Desc.Width = W;
    Desc.Height = H;
    Desc.Depth = (Type == VK_IMAGE_TYPE_3D) ? Layers : 1u;
    Desc.Layers = (Type == VK_IMAGE_TYPE_3D) ? 1u : Layers;
    Desc.Levels = Levels;
    Desc.Usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (DepthFormat) Desc.Usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (!::SplatPortEngine::Renderer::Vulkan::FormatIsCompressed(Format) && !DepthFormat)
        Desc.Flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
    if (CubeWant) Desc.Flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (!::SplatPortEngine::Renderer::Vulkan::CreateImage(Entry.Img, Desc)) return false;
    Entry.Tex.ImagePtr = &Entry.Img;
    return true;
}

void RefreshBoundRenderTexture(uint32_t Unit, uint8_t* Mem) {
    auto& S = State();
    if (Unit >= S.BoundTextures.size()) return;
    const auto& Bound = S.BoundTextures[Unit];
    if (!Bound.Address) return;
    const uint32_t Image = ReadDescriptorWord(Bound.Descriptor.data(), SurfaceOffset::Image);
    const uint64_t ColorRev = S.EffectiveColorRevision();
    const uint64_t DepthRev = S.EffectiveDepthRevision();
    const uint64_t ImgGen = ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration();
    const auto* Entry = S.TextureEntries[Unit].Entry;
    const bool VerifyDirty = (Entry && Entry->Verify);
    auto& Memo = S.BoundAliasMemoEntries[Unit];
    if (!VerifyDirty && Memo.Image == Image && Memo.ColorRev == ColorRev && Memo.DepthRev == DepthRev) {
        if (Memo.IsPlain) return;
        if (Entry && Entry->AliasWatchesValid) {
            bool Changed = false;
            for (const auto& W : Entry->AliasWatches) {
                if (W.Img->ContentGeneration != W.Gen || (W.PendingA && *W.PendingA) || (W.PendingB && *W.PendingB)) {
                    Changed = true;
                    break;
                }
            }
            if (!Changed) return;
        } else if (!S.HasPendingTargetClears && Memo.ImgGen == ImgGen) {
            return;
        }
    }
    if (!VerifyDirty && Entry && Entry->ImageAddr == Image && Entry->DepthRevision == DepthRev && Entry->NoDepthAlias &&
        Entry->ColorRevision == ColorRev && Entry->NoColorAlias) {
        Memo = {Image, ColorRev, DepthRev, ImgGen, true};
        return;
    }

    ColorImageKey First{};
    First[0] = Image;
    const auto DIt = S.DepthMap.lower_bound(First);
    const auto CIt = S.CbMap.lower_bound(First);
    const bool NoDepth = (DIt == S.DepthMap.end() || DIt->first[0] != Image);
    const bool NoColor = (CIt == S.CbMap.end() || CIt->first[0] != Image);
    if (NoDepth && NoColor) {
        Memo = {Image, ColorRev, DepthRev, ImgGen, true};
        return;
    }
    const auto Snapshot = Bound;
    UploadTexture(Snapshot.Address, Unit, Mem, Snapshot.Descriptor.data());
    S.BoundAliasMemoEntries[Unit] = {Image, ColorRev, DepthRev,
                                     ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration(), false};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void InvalidateTextures(uint32_t Addr, uint32_t Size) {
    PerfScope Scope(PerfSlot::Invalidate);
    // Global blanket invalidation (0xFFFFFFFF) matches main/Cemu: real CPU writes flush their own range.
    if (!Size || !Addr || Size == 0xFFFFFFFFu) return;
    auto& S = Internal::State();
    const uint64_t Start = Addr;
    const uint64_t End = uint64_t(Addr) + Size;

    if (S.TexAddrIndexedCount != S.TexMap.size()) {
        S.TexAddrIndex.clear();
        S.TexAddrIndex.reserve(S.TexMap.size());
        for (auto& [Key, Entry] : S.TexMap) {
            const uint32_t ImgAddr = Key.second[SurfaceOffset::Image / 4u];
            const uint32_t ImgSize = Key.second[SurfaceOffset::ImageSize / 4u];
            const uint32_t MipAddr = Key.second[SurfaceOffset::Mipmaps / 4u];
            const uint32_t MipSize = Key.second[SurfaceOffset::MipmapSize / 4u];
            TextureAddressRange Range{};
            Range.ImageAddr = ImgAddr;
            Range.ImageEnd = ImgAddr + ImgSize;
            Range.MipAddr = MipAddr;
            Range.MipEnd = MipAddr + MipSize;
            Range.Entry = &Entry;
            S.TexAddrIndex.push_back(Range);
        }
        S.TexAddrIndexedCount = S.TexMap.size();
    }

    auto Overlaps = [Start, End](uint32_t A, uint32_t B) {
        return A && B > A && uint64_t(A) < End && uint64_t(B) > Start;
    };
    for (const auto& Range : S.TexAddrIndex) {
        if (Overlaps(Range.ImageAddr, Range.ImageEnd) || Overlaps(Range.MipAddr, Range.MipEnd)) {
            Range.Entry->Verify = true;
            ++S.TexInvalidationGen;
        }
    }
}

void Invalidate(uint32_t Mode, uint32_t Addr, uint32_t Size) {
    if (!Addr || !Size) return;
    if (Mode & (0x02u | 0x40u)) InvalidateTextures(Addr, Size);
    if (Mode & (0x01u | 0x40u | 0x80u)) {
        Internal::InvalidateVertexCache(Addr, Size);
        Internal::InvalidateIndexCache(Addr, Size);
    }
    if (Mode & 0x40u) Internal::InvalidateGpuStreamoutRange(Addr, Size);
    if (Mode & (0x04u | 0x40u | 0x80u)) Internal::InvalidateUniformCache(Addr, Size);
    if (Mode & (0x08u | 0x40u)) Internal::InvalidateShaderCache(Addr, Size);
}

void BindTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor) {
    UploadTexture(TexAddr, Slot, Mem, Descriptor);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
