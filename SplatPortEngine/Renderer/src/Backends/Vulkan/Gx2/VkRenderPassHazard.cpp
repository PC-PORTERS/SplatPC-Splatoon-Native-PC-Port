#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace VkRenderPassHazardDetail {

bool ImageIsBoundColor(const FramebufferState& Fb, const ::SplatPortEngine::Renderer::Vulkan::Image* Img,
                       uint32_t& OutSlot) {
    for (uint32_t I = 0u; I < 8u; ++I) {
        if (Fb.Colors[I] && &Fb.Colors[I]->Img == Img) {
            OutSlot = I;
            return true;
        }
    }
    return false;
}

} // namespace VkRenderPassHazardDetail

using namespace VkRenderPassHazardDetail;

void PrepareRenderPassTargetHazards(const FramebufferState& Fb, bool StreamoutOnly) {
    if (::SplatPortEngine::Renderer::Vulkan::IsGpuDirty()) {
        ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirtyFor(
            VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        return;
    }
    if (StreamoutOnly) {
        ::SplatPortEngine::Renderer::Vulkan::SyncPrologueIfDirty(
            VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT);
        return;
    }
    std::array<::SplatPortEngine::Renderer::Vulkan::Image*, 9> AttachImgs{};
    size_t AttachCount = 0u;
    VkPipelineStageFlags2 DstStage = 0u;
    VkAccessFlags2 DstAccess = 0u;
    bool AllCleared = true;
    uint32_t BaseW = 0u;
    uint32_t BaseH = 0u;
    auto CheckAttachmentExtent = [&](const ::SplatPortEngine::Renderer::Vulkan::Image& Img) {
        if (BaseW == 0u && BaseH == 0u) {
            BaseW = Img.Desc.Width;
            BaseH = Img.Desc.Height;
        } else if (Img.Desc.Width != BaseW || Img.Desc.Height != BaseH) {
            AllCleared = false;
        }
    };
    for (ColorTarget* T : Fb.Colors) {
        if (!T) continue;
        AttachImgs[AttachCount++] = &T->Img;
        DstStage |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        DstAccess |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        CheckAttachmentExtent(T->Img);
        if (!T->PendingClear) AllCleared = false;
    }
    if (Fb.Depth) {
        AttachImgs[AttachCount++] = &Fb.Depth->Img;
        DstStage |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        DstAccess |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        CheckAttachmentExtent(Fb.Depth->Img);
        if (!Fb.Depth->PendingDepthClear || (Fb.Depth->Stencil && !Fb.Depth->PendingStencilClear)) AllCleared = false;
    }
    ::SplatPortEngine::Renderer::Vulkan::SyncImagesForWrite(AttachImgs.data(), AttachCount, DstStage, DstAccess,
                                                            AllCleared && AttachCount > 0u);
}

void RecordEndedRenderPassWrites(const FramebufferState& Fb, uint8_t ColorMask, bool DepthWritten, bool StreamoutOnly) {
    if (StreamoutOnly) return;
    for (unsigned I = 0u; I < 8u; ++I) {
        if (Fb.Colors[I] && (ColorMask & (1u << I)) != 0u) {
            ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(Fb.Colors[I]->Img,
                                                                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                                                     VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        }
    }
    if (Fb.Depth && DepthWritten) {
        ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(
            Fb.Depth->Img, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    }
}

void SyncDrawTextureHazards(::SplatPortEngine::Renderer::Vulkan::Image* const* Images,
                            const VkPipelineStageFlags2* Stages, size_t Count, bool StreamoutOnly,
                            VkImageAspectFlags& OutFeedbackAspects) {
    OutFeedbackAspects = 0u;
    auto& S = State();
    // End a previous mismatched render pass first so its attachment writes are recorded before read hazard checks.
    if (IsRenderingActive() && !ActiveRenderingMatches(S.Framebuffer, StreamoutOnly)) EndRendering();
    if (Count == 0u) {
        ::SplatPortEngine::Renderer::Vulkan::SyncPrologueIfDirty(
            VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT);
        return;
    }

    const bool HasDynamicFeedback = ::SplatPortEngine::Renderer::Vulkan::GetCaps().AttachmentFeedbackLoopDynamicState;
    bool NeedSplitForFeedback = false;

    std::array<::SplatPortEngine::Renderer::Vulkan::Image*, 36> ExternalImgs;
    size_t ExternalCount = 0u;
    VkPipelineStageFlags2 ExternalDstStages = 0u;

    for (size_t I = 0u; I < Count; ++I) {
        auto* Img = Images[I];
        if (!Img || !Img->Handle) continue;

        uint32_t ColorSlot = 0u;
        if (!StreamoutOnly && ImageIsBoundColor(S.Framebuffer, Img, ColorSlot)) {
            OutFeedbackAspects |= VK_IMAGE_ASPECT_COLOR_BIT;
            const bool FbStageOnly = (Stages[I] & ~VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT) == 0u;
            const bool WrittenInActivePass =
                IsRenderingActive() && (ActiveRenderPassColorWriteMask() & (1u << ColorSlot)) != 0u;
            if (!HasDynamicFeedback || !FbStageOnly || WrittenInActivePass) {
                NeedSplitForFeedback = true;
                ExternalImgs[ExternalCount++] = Img;
                ExternalDstStages |= Stages[I];
            }
            continue;
        }

        if (!StreamoutOnly && S.Framebuffer.Depth && &S.Framebuffer.Depth->Img == Img) {
            if (!S.Raster.DepthTest && !S.Raster.StencilTest && (!HasDynamicFeedback || IsRenderingActive())) {
                if (IsRenderingActive()) EndRendering();
                S.Framebuffer.Depth = nullptr;
                ExternalImgs[ExternalCount++] = Img;
                ExternalDstStages |= Stages[I];
                continue;
            }
            OutFeedbackAspects |= VK_IMAGE_ASPECT_DEPTH_BIT |
                                  (S.Framebuffer.Depth->Stencil ? VkImageAspectFlags(VK_IMAGE_ASPECT_STENCIL_BIT) : 0u);
            const bool FbStageOnly = (Stages[I] & ~VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT) == 0u;
            const bool WrittenInActivePass = IsRenderingActive() && ActiveRenderPassDepthWritten();
            if (!HasDynamicFeedback || !FbStageOnly || WrittenInActivePass) {
                NeedSplitForFeedback = true;
                ExternalImgs[ExternalCount++] = Img;
                ExternalDstStages |= Stages[I];
            }
            continue;
        }

        ExternalImgs[ExternalCount++] = Img;
        ExternalDstStages |= Stages[I];
    }

    if (NeedSplitForFeedback) EndRendering();
    if (ExternalCount > 0u) {
        ::SplatPortEngine::Renderer::Vulkan::SyncImagesForRead(ExternalImgs.data(), ExternalCount, ExternalDstStages,
                                                               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    } else {
        ::SplatPortEngine::Renderer::Vulkan::SyncPrologueIfDirty(
            VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT);
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
