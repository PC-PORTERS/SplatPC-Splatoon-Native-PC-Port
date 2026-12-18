#include "Gx2/RenderApi.hpp"
#include <cmath>
#include "Gx2/Detile.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Utils/Math.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

static void UnormBitWidths(VkFormat Format, uint32_t Bits[4]) {
    auto Set = [&](uint32_t R, uint32_t G, uint32_t B, uint32_t A) {
        Bits[0] = R;
        Bits[1] = G;
        Bits[2] = B;
        Bits[3] = A;
    };
    Set(0, 0, 0, 0);
    switch (Format) {
    case VK_FORMAT_R8_UNORM: Set(8, 0, 0, 0); break;
    case VK_FORMAT_R8G8_UNORM: Set(8, 8, 0, 0); break;
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_UNORM: Set(8, 8, 8, 8); break;
    case VK_FORMAT_R16_UNORM: Set(16, 0, 0, 0); break;
    case VK_FORMAT_R16G16_UNORM: Set(16, 16, 0, 0); break;
    case VK_FORMAT_R16G16B16A16_UNORM: Set(16, 16, 16, 16); break;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: Set(10, 10, 10, 2); break;
    case VK_FORMAT_R5G6B5_UNORM_PACK16: Set(5, 6, 5, 0); break;
    default: break;
    }
}

namespace Internal {
VkClearColorValue MakeTargetClearColor(const ColorTarget& Target, const std::array<float, 4>& Color) {
    VkClearColorValue Val{};
    if (Target.Fmt.Integer) {
        for (unsigned C = 0; C < 4u; ++C) {
            if (IsSignedIntVkFormat(Target.Fmt.Attachment) || (Target.Gx2Format & 0xF00u) == 0x300u)
                Val.int32[C] = static_cast<int32_t>(Color[C]);
            else
                Val.uint32[C] = static_cast<uint32_t>(std::max(0.0f, Color[C]));
        }
    } else {
        uint32_t Bits[4]{};
        UnormBitWidths(Target.Fmt.Attachment, Bits);
        for (unsigned C = 0; C < 4u; ++C) Val.float32[C] = Utils::QuantizeUnorm(Color[C], Bits[C]);
    }
    return Val;
}

void ClearBoundTargets(bool Color, bool Depth, bool Stencil) {
    auto& S = State();
    ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteClear(
        Color ? (Depth ? "ClearBuf" : "ClearCol") : "ClearDS", S.CurrentFboId, S.Framebuffer.Valid, S.TargetMasks,
        S.Framebuffer.Depth != nullptr, S.Raster.ClearColor[0], S.Raster.ClearColor[1], S.Raster.ClearColor[2],
        S.Raster.ClearColor[3], S.Raster.ClearDepth, S.DisplayExtent.width, S.DisplayExtent.height);
    if (!S.Framebuffer.Valid) return;
    if (!S.Raster.ScissorTest && !IsRenderingActive()) {
        if (Color) {
            for (unsigned I = 0; I < 8u; ++I) {
                if (auto* Target = S.Framebuffer.Colors[I]) {
                    Target->PendingClear = true;
                    Target->PendingClearColor = MakeTargetClearColor(*Target, S.Raster.ClearColor);
                    S.HasPendingTargetClears = true;
                }
            }
        }
        auto DeferDepth = [&](DepthTarget* D) {
            if (!D) return;
            if (Depth) {
                D->PendingDepthClear = true;
                D->PendingClearDepth = float(std::clamp(S.Raster.ClearDepth, 0.0, 1.0));
                S.HasPendingTargetClears = true;
            }
            if (Stencil && D->Stencil) {
                D->PendingStencilClear = true;
                D->PendingClearStencil = S.Raster.ClearStencil & 255u;
                S.HasPendingTargetClears = true;
            }
        };
        if (S.Framebuffer.Depth)
            DeferDepth(S.Framebuffer.Depth);
        else if ((Depth || Stencil) && S.DepthTargetPtr)
            DeferDepth(S.DepthTargetPtr);
        return;
    }
    if (!EnsureRendering()) return;
    const VkRect2D Area = GetRenderArea();
    VkClearRect Rect{};
    Rect.layerCount = 1;
    Rect.rect = Area;
    if (S.Raster.ScissorTest) {
        Rect.rect =
            Renderer::Gx2::ResolutionScissor(S.Raster.Scissor.data(), Area.extent, FramebufferCoordinateScale());
        if (!Rect.rect.extent.width || !Rect.rect.extent.height) return;
    }

    std::vector<VkClearAttachment> Clears;
    if (Color) {
        for (unsigned I = 0; I < 8u; ++I) {
            auto* Target = S.Framebuffer.Colors[I];
            if (!Target) continue;
            VkClearAttachment Att{};
            Att.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            Att.colorAttachment = I;
            Att.clearValue.color = MakeTargetClearColor(*Target, S.Raster.ClearColor);
            Clears.push_back(Att);
        }
    }
    if (auto* D = S.Framebuffer.Depth) {
        VkImageAspectFlags Aspect = 0;
        if (Depth) Aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if (Stencil && D->Stencil) Aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
        if (Aspect) {
            VkClearAttachment Att{};
            Att.aspectMask = Aspect;
            Att.clearValue.depthStencil = {float(std::clamp(S.Raster.ClearDepth, 0.0, 1.0)),
                                           S.Raster.ClearStencil & 255u};
            Clears.push_back(Att);
        }
    }
    if (!Clears.empty()) {
        vkCmdClearAttachments(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), uint32_t(Clears.size()),
                              Clears.data(), 1, &Rect);
        for (const auto& C : Clears) {
            if (C.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) {
                ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(
                    S.Framebuffer.Colors[C.colorAttachment]->Img, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            } else {
                ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(
                    S.Framebuffer.Depth->Img,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
            }
        }
    }
    if ((Depth || Stencil) && !S.Framebuffer.Depth && S.DepthTargetPtr && S.DepthTargetPtr->Img.Handle) {
        const VkImageAspectFlags Aspect =
            (Depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : 0u) |
            ((Stencil && S.DepthTargetPtr->Stencil) ? VkImageAspectFlags(VK_IMAGE_ASPECT_STENCIL_BIT) : 0u);
        if (Aspect) {
            EndRendering();
            ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(S.DepthTargetPtr->Img, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                                                   VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                                                   Aspect == S.DepthTargetPtr->Img.Aspect);
            const VkClearDepthStencilValue Val{float(std::clamp(S.Raster.ClearDepth, 0.0, 1.0)),
                                               S.Raster.ClearStencil & 255u};
            const VkImageSubresourceRange Range{Aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
            vkCmdClearDepthStencilImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(),
                                        S.DepthTargetPtr->Img.Handle, VK_IMAGE_LAYOUT_GENERAL, &Val, 1, &Range);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(
                S.DepthTargetPtr->Img, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        }
    }
}

void RecordDrawTargetWrites(const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend) {
    auto& S = State();
    const VkRect2D Area = GetRenderArea();
    const auto Scale = FramebufferCoordinateScale();
    const auto& G = S.Raster;
    int32_t X0 = Area.offset.x, Y0 = Area.offset.y;
    int32_t X1 = Area.offset.x + int32_t(Area.extent.width);
    int32_t Y1 = Area.offset.y + int32_t(Area.extent.height);
    if (G.ScissorTest) {
        const VkRect2D Sc = Renderer::Gx2::ResolutionScissor(G.Scissor.data(), Area.extent, Scale);
        X0 = std::max(X0, Sc.offset.x);
        Y0 = std::max(Y0, Sc.offset.y);
        X1 = std::min(X1, Sc.offset.x + int32_t(Sc.extent.width));
        Y1 = std::min(Y1, Sc.offset.y + int32_t(Sc.extent.height));
    }
    const VkViewport Vp =
        Renderer::Gx2::ResolutionViewport(G.Viewport.data(), G.ClipUpperLeft, G.DepthRange.data(), Scale);
    const float VpTop = (Vp.height < 0.0f) ? (Vp.y + Vp.height) : Vp.y;
    const float VpBot = (Vp.height < 0.0f) ? Vp.y : (Vp.y + Vp.height);
    X0 = std::max(X0, int32_t(std::floor(Vp.x)) - 1);
    Y0 = std::max(Y0, int32_t(std::floor(VpTop)) - 1);
    X1 = std::min(X1, int32_t(std::ceil(Vp.x + Vp.width)) + 1);
    Y1 = std::min(Y1, int32_t(std::ceil(VpBot)) + 1);
    const VkRect2D DrawRect{{std::max(0, X0), std::max(0, Y0)},
                            {uint32_t(std::max(0, X1 - std::max(0, X0))), uint32_t(std::max(0, Y1 - std::max(0, Y0)))}};

    uint8_t ColorMask = 0u;
    for (unsigned A = 0; A < 8u; ++A) {
        if (ColorTarget* Cb = S.Framebuffer.Colors[A]; Cb && Blend[A].colorWriteMask) {
            ColorMask |= static_cast<uint8_t>(1u << A);
            const uint64_t Gen = ++Cb->Img.ContentGeneration;
            Cb->DirtyWrites[Gen & (Cb->DirtyWrites.size() - 1u)] = {Gen, DrawRect};
        }
    }
    const bool DepthWritten =
        S.Framebuffer.Depth && ((S.Raster.DepthTest && S.Raster.DepthWrite) || S.Raster.StencilTest);
    if (DepthWritten) ++S.Framebuffer.Depth->Img.ContentGeneration;
    NoteActiveRenderPassWrite(ColorMask, DepthWritten);
}
} // namespace Internal

void ClearColor(float R, float G, float B, float A) {
    Internal::State().Raster.ClearColor = {R, G, B, A};
    Internal::ClearBoundTargets(true, false, false);
}

void ClearDepthStencil(float Depth, uint8_t Stencil, uint32_t ClearMode) {
    auto& S = Internal::State();
    if (ClearMode & Renderer::Gx2::ClearFlag::Depth) S.Raster.ClearDepth = Depth;
    if (ClearMode & Renderer::Gx2::ClearFlag::Stencil) S.Raster.ClearStencil = Stencil;
    if (ClearMode & (Renderer::Gx2::ClearFlag::Depth | Renderer::Gx2::ClearFlag::Stencil)) {
        Internal::ClearBoundTargets(false, (ClearMode & Renderer::Gx2::ClearFlag::Depth) != 0u,
                                    (ClearMode & Renderer::Gx2::ClearFlag::Stencil) != 0u);
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
