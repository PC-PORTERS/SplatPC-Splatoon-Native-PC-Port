#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkImages.hpp"

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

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

    auto CheckWatchesChanged = [](const TextureEntry& E) -> bool {
        for (const auto& W : E.AliasWatches) {
            if (W.Img->ContentGeneration != W.Gen || (W.PendingA && *W.PendingA) || (W.PendingB && *W.PendingB)) {
                return true;
            }
        }
        return false;
    };

    auto TryDirectRefresh = [&](TextureEntry& E) -> bool {
        if (E.DirectAlias == DirectAliasKind::None || !E.DirectAliasTex) return false;
        if (E.DirectAlias == DirectAliasKind::Color && E.DirectColorTarget) {
            FlushPendingColorClear(*E.DirectColorTarget);
            E.DirectAliasTex->Swizzle = E.DirectAliasSwizzle;
            BindUnit(Unit, E.DirectAliasTex);
            if (!E.AliasWatches.empty()) E.AliasWatches[0].Gen = E.DirectColorTarget->Img.ContentGeneration;
            Memo = {Image, ColorRev, DepthRev, ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration(), false};
            return true;
        }
        if (E.DirectAlias == DirectAliasKind::Depth && E.DirectDepthTarget) {
            FlushPendingDepthClear(*E.DirectDepthTarget);
            E.DirectAliasTex->Swizzle = E.DirectAliasSwizzle;
            BindUnit(Unit, E.DirectAliasTex);
            if (!E.AliasWatches.empty()) E.AliasWatches[0].Gen = E.DirectDepthTarget->Img.ContentGeneration;
            Memo = {Image, ColorRev, DepthRev, ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration(), false};
            return true;
        }
        return false;
    };

    if (!VerifyDirty && Memo.Image == Image && Memo.ColorRev == ColorRev && Memo.DepthRev == DepthRev) {
        if (Memo.IsPlain) return;
        if (Entry && Entry->AliasWatchesValid) {
            if (!CheckWatchesChanged(*Entry)) return;
            if (TryDirectRefresh(*Entry)) return;
        } else if (!S.HasPendingTargetClears && Memo.ImgGen == ImgGen) {
            return;
        }
    }

    if (!VerifyDirty && Entry && Entry->ImageAddr == Image && Entry->DepthRevision == DepthRev && Entry->NoDepthAlias &&
        Entry->ColorRevision == ColorRev && Entry->NoColorAlias) {
        Memo = {Image, ColorRev, DepthRev, ImgGen, true};
        return;
    }

    const auto* DBucket = S.FindDepthBucket(Image);
    const auto* CBucket = S.FindColorBucket(Image);
    if (!DBucket && !CBucket) {
        if (Entry && (Entry->ImageAddr == Image || Entry->AliasImageAddr == Image)) {
            Entry->NoDepthAlias = true;
            Entry->NoColorAlias = true;
            Entry->DepthRevision = DepthRev;
            Entry->ColorRevision = ColorRev;
            Entry->DepthBucketRev = 0u;
            Entry->ColorBucketRev = 0u;
            Entry->DirectAlias = DirectAliasKind::None;
        }
        Memo = {Image, ColorRev, DepthRev, ImgGen, true};
        return;
    }

    const uint64_t DRev = DBucket ? DBucket->Revision : 0u;
    const uint64_t CRev = CBucket ? CBucket->Revision : 0u;
    if (!VerifyDirty && Entry && Entry->AliasImageAddr == Image && Entry->AliasWatchesValid &&
        Entry->DepthBucketRev == DRev && Entry->ColorBucketRev == CRev &&
        !(Entry->Tex.Compressed && Entry->MipLevels > 1u)) {
        Entry->DepthRevision = DepthRev;
        Entry->ColorRevision = ColorRev;
        Memo.Image = Image;
        Memo.ColorRev = ColorRev;
        Memo.DepthRev = DepthRev;
        Memo.IsPlain = false;
        if (!CheckWatchesChanged(*Entry)) {
            Memo.ImgGen = ImgGen;
            return;
        }
        if (TryDirectRefresh(*Entry)) return;
    }

    const auto Snapshot = Bound;
    UploadTexture(Snapshot.Address, Unit, Mem, Snapshot.Descriptor.data());
    S.BoundAliasMemoEntries[Unit] = {Image, ColorRev, DepthRev,
                                     ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration(), false};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
