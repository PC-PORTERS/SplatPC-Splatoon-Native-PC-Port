#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/BlockInvalidationTable.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace TextureManagerDetail {
BlockInvalidationTable Invalidations;
}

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

static uint64_t DenseLargeTextureHash(const uint8_t* Ptr, uint32_t Bytes, bool Compressed) {
    if (Bytes <= (512u << 10)) return Utils::HashBytes(Ptr, Bytes);
    uint64_t H = Utils::HashBytes(Ptr, 256u) ^ Utils::HashBytes(Ptr + Bytes - 256u, 256u);
    const uint32_t Span = Bytes - 512u;
    const uint32_t MinStep = Compressed ? 2040u : 1016u;
    const uint32_t Step = std::max<uint32_t>(MinStep, ((Span / 256u) & ~15u) | 8u);
    const uint32_t Limit = Bytes - 256u;
    for (uint32_t Off = 256u; Off + 8u <= Limit; Off += Step) {
        uint64_t W = 0u;
        std::memcpy(&W, Ptr + Off, 8u);
        H = std::rotl(H + W + Off, 13);
    }
    return Utils::Avalanche64(H ^ Bytes);
}

uint64_t TextureRegionInvalidateStamp(uint32_t ImgAddr, uint32_t ImgSize, uint32_t MipAddr, uint32_t MipSize) {
    uint64_t Stamp = (ImgAddr && ImgSize) ? TextureManagerDetail::Invalidations.QueryStamp(ImgAddr, ImgSize) : 0u;
    if (MipAddr && MipSize)
        Stamp ^= TextureManagerDetail::Invalidations.QueryStamp(MipAddr, MipSize) * 0x9E3779B97F4A7C15ull;
    return Stamp;
}

bool IsTextureVerifyDirty(const RenderState& S, TextureEntry& Entry, const uint8_t* Data) {
    if (Entry.Verify) return true;
    if (Entry.InvalidateGen == S.TexInvalidationGen) return false;
    const uint32_t MipAddr = Data ? ReadDescriptorWord(Data, SurfaceOffset::Mipmaps) : Entry.MipAddr;
    const uint32_t MipSize = Data ? ReadDescriptorWord(Data, SurfaceOffset::MipmapSize) : Entry.MipSize;
    const uint64_t Stamp = TextureRegionInvalidateStamp(Entry.ImageAddr, Entry.ImageSize, MipAddr, MipSize);
    if (Stamp != Entry.InvalidateStamp) {
        Entry.Verify = true;
        return true;
    }
    Entry.InvalidateGen = S.TexInvalidationGen;
    return false;
}

void ResetTextureInvalidations() {
    TextureManagerDetail::Invalidations.Reset();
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
        H0 ^= (Bytes > (512u << 10)) ? DenseLargeTextureHash(Mem + Addr, Bytes, Compressed)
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
    auto* Entry = S.TextureEntries[Unit];
    const bool VerifyDirty = (Entry && IsTextureVerifyDirty(S, *Entry, nullptr));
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
    Internal::TextureManagerDetail::Invalidations.Invalidate(Addr, Size);
    ++Internal::State().TexInvalidationGen;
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
