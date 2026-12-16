#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Utils/Binary.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {
bool CopyCpuSurface(const uint8_t* Src, uint32_t SrcMip, uint32_t SrcSlice, const uint8_t* Dst, uint32_t DstMip,
                    uint32_t DstSlice, uint8_t* Mem);
} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

static void FillTargetViewDescriptor(const uint8_t* Surf, uint32_t Mip, uint32_t Slice,
                                     std::array<uint8_t, Renderer::Gx2::SurfaceOffset::SizeOf + 0x28>& Out) {
    std::memcpy(Out.data(), Surf, Renderer::Gx2::SurfaceOffset::SizeOf);
    Utils::WriteBe32(Out, Renderer::Gx2::ColorBufferOffset::ViewMip, Mip);
    Utils::WriteBe32(Out, Renderer::Gx2::ColorBufferOffset::ViewFirstSlice, Slice);
    Utils::WriteBe32(Out, Renderer::Gx2::ColorBufferOffset::ViewNumSlices, 1u);
}

void CopySurface(const uint8_t* Src, uint32_t SrcMip, uint32_t SrcSlice, const uint8_t* Dst, uint32_t DstMip,
                 uint32_t DstSlice, uint8_t* Mem) {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || !Src || !Dst ||
        SrcMip >= std::max(1u, Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::MipLevels)) ||
        DstMip >= std::max(1u, Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::MipLevels))) {
        return;
    }
    if (Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::TileMode) == 16u ||
        Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::TileMode) == 16u) {
        Internal::CopyCpuSurface(Src, SrcMip, SrcSlice, Dst, DstMip, DstSlice, Mem);
        return;
    }

    auto& S = Internal::State();
    const auto SavedColors = S.ColorTargets;
    const auto SavedColorKeys = S.ColorTargetKeys;
    auto* SavedDepth = S.DepthTargetPtr;
    const auto SavedDepthKey = S.DepthTargetKey;
    const bool SrcDepth = (Internal::ReadDescriptorWord(Src, Renderer::Gx2::SurfaceOffset::Use) & 4u) != 0u;
    const bool DstDepth = (Internal::ReadDescriptorWord(Dst, Renderer::Gx2::SurfaceOffset::Use) & 4u) != 0u;
    std::array<uint8_t, Renderer::Gx2::SurfaceOffset::SizeOf + 0x28> Sw{}, Dw{};
    FillTargetViewDescriptor(Src, SrcMip, SrcSlice, Sw);
    FillTargetViewDescriptor(Dst, DstMip, DstSlice, Dw);

    const ColorImageKey Sk = Internal::BuildColorImageKey(0, Mem, Sw.data());
    const ColorImageKey Dk = Internal::BuildColorImageKey(0, Mem, Dw.data());
    auto FindView = [&](auto& Map) -> typename std::remove_reference_t<decltype(Map)>::mapped_type* {
        ColorImageKey Low{};
        Low[0] = Sk[0];
        for (auto It = Map.lower_bound(Low); It != Map.end() && It->first[0] == Sk[0]; ++It) {
            const auto& K = It->first;
            if (std::equal(K.begin(), K.begin() + 7, Sk.begin()) && std::max(1u, K[7]) == 1u && K[8] == Sk[8]) {
                return &It->second;
            }
        }
        return nullptr;
    };

    ::SplatPortEngine::Renderer::Vulkan::Image* SrcImg = nullptr;
    DepthTarget* SrcDepthTarget = nullptr;
    uint32_t SourceLevel = 0;
    if (SrcDepth) {
        if (auto* D = FindView(S.DepthMap)) {
            Internal::FlushPendingDepthClear(*D);
            SrcImg = &D->Img;
            SrcDepthTarget = D;
        }
    } else if (auto* C = FindView(S.CbMap)) {
        Internal::FlushPendingColorClear(*C);
        SrcImg = &C->Img;
    }

    bool HasTemporary = false;
    if (!SrcImg) {
        std::array<uint8_t, Renderer::Gx2::TextureOffset::SizeOf> TexDesc{};
        std::copy_n(Src, Renderer::Gx2::SurfaceOffset::SizeOf, TexDesc.data());
        auto WBe = [&](uint32_t Off, uint32_t V) {
            for (uint32_t I = 0; I < 4u; ++I) TexDesc[Off + I] = uint8_t(V >> (24u - I * 8u));
        };
        WBe(Renderer::Gx2::TextureOffset::ViewMip, SrcMip);
        WBe(Renderer::Gx2::TextureOffset::ViewNumMips, 1u);
        WBe(Renderer::Gx2::TextureOffset::ViewFirstSlice, SrcSlice);
        WBe(Renderer::Gx2::TextureOffset::ViewNumSlices, 1u);
        WBe(Renderer::Gx2::TextureOffset::Regs + 0x08u, 0x06880000u);
        const auto SavedBound = S.BoundTextures[31];
        const auto SavedUnits = S.Units[31];
        auto* SavedEntry = S.TextureEntries[31];
        S.TextureEntries[31] = nullptr;
        UploadTexture(1u, 31u, Mem, TexDesc.data());
        S.BoundTextures[31] = SavedBound;
        S.Units[31] = SavedUnits;
        S.TextureEntries[31] = SavedEntry;
        const auto It = S.TexMap.find(Internal::BuildTextureImageKey(Mem, TexDesc.data()));
        if (It == S.TexMap.end() || !It->second.Img.Handle) {
            S.ColorTargets = SavedColors;
            S.DepthTargetPtr = SavedDepth;
            Internal::BindTargetFramebuffer();
            return;
        }
        HasTemporary = true;
        SrcImg = &It->second.Img;
        SourceLevel = SrcMip;
    }

    ColorTarget* DstColor = nullptr;
    DepthTarget* DstDepthTarget = nullptr;
    if (DstDepth) {
        SetDepthBuffer(1, Mem, Dw.data());
        DstDepthTarget = S.DepthTargetPtr;
    } else {
        SetColorBuffer(1, Mem, Dw.data(), 0);
        DstColor = S.ColorTargets[0];
    }
    const uint32_t W = std::min(std::max(1u, Sk[2] >> SrcMip), std::max(1u, Dk[2] >> DstMip));
    const uint32_t H = std::min(std::max(1u, Sk[3] >> SrcMip), std::max(1u, Dk[3] >> DstMip));
    const bool FullDst = (DstMip == 0u && DstSlice == 0u && W >= Dk[2] && H >= Dk[3]);
    if (DstColor) {
        if (FullDst)
            DstColor->PendingClear = false;
        else
            Internal::FlushPendingColorClear(*DstColor);
    }
    if (DstDepthTarget) {
        if (FullDst) {
            DstDepthTarget->PendingDepthClear = false;
            DstDepthTarget->PendingStencilClear = false;
        } else {
            Internal::FlushPendingDepthClear(*DstDepthTarget);
        }
    }
    if (SrcDepth && !DstDepth && !HasTemporary && SrcDepthTarget && DstColor) {
        Internal::DepthToColorPass(*SrcDepthTarget, *DstColor, W, H);
        if (DstMip == 0u && DstSlice == 0u && W == SrcDepthTarget->Width && H == SrcDepthTarget->Height) {
            DstColor->DepthAliasSource = SrcDepthTarget;
            DstColor->DepthAliasSrcGen = SrcDepthTarget->Img.ContentGeneration;
            DstColor->DepthAliasDstGen = DstColor->Img.ContentGeneration;
        }
    } else if (SrcDepth == DstDepth && (DstColor || DstDepthTarget)) {
        ::SplatPortEngine::Renderer::Vulkan::Image& DstImg = DstColor ? DstColor->Img : DstDepthTarget->Img;
        if (SrcImg->Handle && DstImg.Handle) {
            Internal::EndRendering();
            VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(*SrcImg, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                  VK_ACCESS_2_TRANSFER_READ_BIT);
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(DstImg, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                   VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
            const VkImageAspectFlags Aspect = SrcDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
            const uint32_t SwMax = std::max(1u, Sk[2] >> SrcMip), ShMax = std::max(1u, Sk[3] >> SrcMip);
            const uint32_t DwMax = std::max(1u, Dk[2] >> DstMip), DhMax = std::max(1u, Dk[3] >> DstMip);
            const uint32_t Cw =
                std::max(1u, uint32_t(uint64_t(W) * std::max(1u, SrcImg->Desc.Width >> SourceLevel) / SwMax));
            const uint32_t Ch =
                std::max(1u, uint32_t(uint64_t(H) * std::max(1u, SrcImg->Desc.Height >> SourceLevel) / ShMax));
            const uint32_t DwPx = std::max(1u, uint32_t(uint64_t(W) * DstImg.Desc.Width / DwMax));
            const uint32_t DhPx = std::max(1u, uint32_t(uint64_t(H) * DstImg.Desc.Height / DhMax));
            const auto SrcFmt = Internal::GetVkFormat(Sk[1]);
            const auto DstFmt = Internal::GetVkFormat(Dk[1]);
            const bool SameFmt = (SrcImg->Desc.Format == DstImg.Desc.Format);
            if (!SrcDepth && !SrcFmt.Compressed && DstFmt.Compressed && SrcFmt.Bpp == DstFmt.Block) {
                const uint32_t CwBlk = std::max(1u, uint32_t(SrcImg->Desc.Width >> SourceLevel));
                const uint32_t ChBlk = std::max(1u, uint32_t(SrcImg->Desc.Height >> SourceLevel));
                if (CwBlk == (DwMax + 3u) / 4u && ChBlk == (DhMax + 3u) / 4u) {
                    Internal::CopyBlockEncodedImage(*SrcImg, SourceLevel, 0u, CwBlk, ChBlk, DstImg, 0u, 0u, DwMax,
                                                    DhMax, DstFmt.Block);
                }
            } else if (SameFmt && Cw == DwPx && Ch == DhPx) {
                VkImageCopy Reg{};
                Reg.srcSubresource = {Aspect, SourceLevel, 0, 1};
                Reg.dstSubresource = {Aspect, 0, 0, 1};
                Reg.extent = {Cw, Ch, 1};
                vkCmdCopyImage(Cb, SrcImg->Handle, VK_IMAGE_LAYOUT_GENERAL, DstImg.Handle, VK_IMAGE_LAYOUT_GENERAL, 1,
                               &Reg);
            } else if ((!SrcDepth || SameFmt) &&
                       ::SplatPortEngine::Renderer::Vulkan::FormatIsInteger(SrcImg->Desc.Format) ==
                           ::SplatPortEngine::Renderer::Vulkan::FormatIsInteger(DstImg.Desc.Format) &&
                       !::SplatPortEngine::Renderer::Vulkan::FormatIsCompressed(DstImg.Desc.Format) &&
                       ::SplatPortEngine::Renderer::Vulkan::FormatSupports(SrcImg->Desc.Format,
                                                                           VK_FORMAT_FEATURE_BLIT_SRC_BIT) &&
                       ::SplatPortEngine::Renderer::Vulkan::FormatSupports(DstImg.Desc.Format,
                                                                           VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
                VkImageBlit Blit{};
                Blit.srcSubresource = {Aspect, SourceLevel, 0, 1};
                Blit.srcOffsets[1] = {int32_t(Cw), int32_t(Ch), 1};
                Blit.dstSubresource = {Aspect, 0, 0, 1};
                Blit.dstOffsets[1] = {int32_t(DwPx), int32_t(DhPx), 1};
                vkCmdBlitImage(Cb, SrcImg->Handle, VK_IMAGE_LAYOUT_GENERAL, DstImg.Handle, VK_IMAGE_LAYOUT_GENERAL, 1,
                               &Blit, VK_FILTER_NEAREST);
            }
            ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(DstImg, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                     VK_ACCESS_2_TRANSFER_WRITE_BIT);
        }
    }

    S.ColorTargets = SavedColors;
    S.ColorTargetKeys = SavedColorKeys;
    S.DepthTargetPtr = SavedDepth;
    S.DepthTargetKey = SavedDepthKey;
    Internal::BindTargetFramebuffer();
    ++S.UniformGeneration[0];
    ++S.UniformGeneration[1];
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
