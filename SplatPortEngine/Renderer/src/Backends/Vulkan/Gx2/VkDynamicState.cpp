#include "Backends/Vulkan/Resolution.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace DynDetail {
bool StreamoutOnly{false};
VkRect2D RenderArea{};
bool ViewportValid{false};
VkViewport LastViewport{};
bool ScissorValid{false};
VkRect2D LastScissor{};
VkCullModeFlags Cull{VK_CULL_MODE_FLAG_BITS_MAX_ENUM};
VkFrontFace Front{VK_FRONT_FACE_MAX_ENUM};
int DepthTest{-1};
int DepthWrite{-1};
VkCompareOp DepthOp{VK_COMPARE_OP_MAX_ENUM};
int StencilTest{-1};
bool FaceValid{false};
std::array<StencilFace, 2> GuestFace{};
bool DepthBiasValid{false};
bool DepthBiasParamsValid{false};
bool DepthBiasEnable{false};
float DepthBiasFactor{0.0f};
float DepthBiasClamp{0.0f};
float DepthBiasUnits{0.0f};
int PrimitiveRestart{-1};
bool BlendValid{false};
std::array<float, 4> BlendConstants{};
bool FeedbackValid{false};
VkImageAspectFlags FeedbackAspects{0};
bool FastValid{false};
uint64_t LastRegGen{UINT64_MAX};
VkPrimitiveTopology LastTopology{VK_PRIMITIVE_TOPOLOGY_MAX_ENUM};
bool LastRestart{false};
bool LastStreamoutOnly{false};
VkRect2D LastRenderArea{};
std::array<float, 2> LastFbScale{};
} // namespace DynDetail

void ResetDynamicTrackingState(bool StreamoutOnlyFlag, const VkRect2D& Area) {
    DynDetail::StreamoutOnly = StreamoutOnlyFlag;
    DynDetail::RenderArea = Area;
    DynDetail::FastValid = false;
}

void ResetDescriptorBindings();

void ResetDynamicCaches() {
    DynDetail::ViewportValid = false;
    DynDetail::ScissorValid = false;
    DynDetail::Cull = VK_CULL_MODE_FLAG_BITS_MAX_ENUM;
    DynDetail::Front = VK_FRONT_FACE_MAX_ENUM;
    DynDetail::DepthTest = -1;
    DynDetail::DepthWrite = -1;
    DynDetail::DepthOp = VK_COMPARE_OP_MAX_ENUM;
    DynDetail::StencilTest = -1;
    DynDetail::FaceValid = false;
    DynDetail::DepthBiasValid = false;
    DynDetail::DepthBiasParamsValid = false;
    DynDetail::PrimitiveRestart = -1;
    DynDetail::BlendValid = false;
    DynDetail::FeedbackValid = false;
    DynDetail::FeedbackAspects = 0u;
    DynDetail::FastValid = false;
    ResetDescriptorBindings();
}

bool ApplyDynamicState(VkCommandBuffer Cb, VkPrimitiveTopology Topology, bool IndexedRestart) {
    const auto& StateRef = State();
    const auto& G = StateRef.Raster;
    const auto Scale = FramebufferCoordinateScale();
    if (DynDetail::FastValid && DynDetail::LastRegGen == StateRef.RegGeneration &&
        DynDetail::LastTopology == Topology && DynDetail::LastRestart == IndexedRestart &&
        DynDetail::LastStreamoutOnly == DynDetail::StreamoutOnly && DynDetail::LastFbScale == Scale &&
        DynDetail::LastRenderArea.offset.x == DynDetail::RenderArea.offset.x &&
        DynDetail::LastRenderArea.offset.y == DynDetail::RenderArea.offset.y &&
        DynDetail::LastRenderArea.extent.width == DynDetail::RenderArea.extent.width &&
        DynDetail::LastRenderArea.extent.height == DynDetail::RenderArea.extent.height) {
        return true;
    }

    const bool Restart =
        IndexedRestart && (!IsListTopology(Topology) || ::SplatPortEngine::Renderer::Vulkan::GetCaps().ListRestart);
    if (int(Restart) != DynDetail::PrimitiveRestart) {
        vkCmdSetPrimitiveRestartEnable(Cb, Restart ? VK_TRUE : VK_FALSE);
        DynDetail::PrimitiveRestart = int(Restart);
    }
    if (DynDetail::StreamoutOnly) {
        DynDetail::LastRegGen = StateRef.RegGeneration;
        DynDetail::LastTopology = Topology;
        DynDetail::LastRestart = IndexedRestart;
        DynDetail::LastStreamoutOnly = true;
        DynDetail::LastRenderArea = DynDetail::RenderArea;
        DynDetail::LastFbScale = Scale;
        DynDetail::FastValid = true;
        return true;
    }
    if (G.Viewport[2] <= 0 || G.Viewport[3] <= 0) {
        DynDetail::FastValid = false;
        return false;
    }

    const VkViewport Vp =
        Renderer::Gx2::ResolutionViewport(G.Viewport.data(), G.ClipUpperLeft, G.DepthRange.data(), Scale);
    if (!DynDetail::ViewportValid || std::memcmp(&Vp, &DynDetail::LastViewport, sizeof(Vp)) != 0) {
        vkCmdSetViewport(Cb, 0, 1, &Vp);
        DynDetail::LastViewport = Vp;
        DynDetail::ViewportValid = true;
    }

    VkRect2D Sc = DynDetail::RenderArea;
    if (G.ScissorTest) {
        Sc = Renderer::Gx2::ResolutionScissor(G.Scissor.data(), DynDetail::RenderArea.extent, Scale);
        if (!Sc.extent.width || !Sc.extent.height) return false;
    }
    if (!DynDetail::ScissorValid || std::memcmp(&Sc, &DynDetail::LastScissor, sizeof(Sc)) != 0) {
        vkCmdSetScissor(Cb, 0, 1, &Sc);
        DynDetail::LastScissor = Sc;
        DynDetail::ScissorValid = true;
    }

    const VkCullModeFlags Cull = G.Cull ? G.CullFace : VkCullModeFlags(VK_CULL_MODE_NONE);
    if (Cull != DynDetail::Cull) {
        vkCmdSetCullMode(Cb, Cull);
        DynDetail::Cull = Cull;
    }

    const VkFrontFace Front = G.ClipUpperLeft
                                  ? G.FrontFace
                                  : (G.FrontFace == VK_FRONT_FACE_COUNTER_CLOCKWISE ? VK_FRONT_FACE_CLOCKWISE
                                                                                    : VK_FRONT_FACE_COUNTER_CLOCKWISE);
    if (Front != DynDetail::Front) {
        vkCmdSetFrontFace(Cb, Front);
        DynDetail::Front = Front;
    }

    if (int(G.DepthTest) != DynDetail::DepthTest) {
        vkCmdSetDepthTestEnable(Cb, G.DepthTest ? VK_TRUE : VK_FALSE);
        DynDetail::DepthTest = int(G.DepthTest);
    }
    if (int(G.DepthWrite) != DynDetail::DepthWrite) {
        vkCmdSetDepthWriteEnable(Cb, G.DepthWrite ? VK_TRUE : VK_FALSE);
        DynDetail::DepthWrite = int(G.DepthWrite);
    }
    if (G.DepthFunc != DynDetail::DepthOp) {
        vkCmdSetDepthCompareOp(Cb, G.DepthFunc);
        DynDetail::DepthOp = G.DepthFunc;
    }
    if (int(G.StencilTest) != DynDetail::StencilTest) {
        vkCmdSetStencilTestEnable(Cb, G.StencilTest ? VK_TRUE : VK_FALSE);
        DynDetail::StencilTest = int(G.StencilTest);
    }
    for (unsigned F = 0; F < 2u; ++F) {
        const auto& S = F ? G.Back : G.Front;
        const VkStencilFaceFlags Mask = F ? VK_STENCIL_FACE_BACK_BIT : VK_STENCIL_FACE_FRONT_BIT;
        if (!DynDetail::FaceValid || !(S == DynDetail::GuestFace[F])) {
            DynDetail::GuestFace[F] = S;
            vkCmdSetStencilOp(Cb, Mask, S.Fail, S.ZPass, S.ZFail, S.Func);
            vkCmdSetStencilCompareMask(Cb, Mask, S.Mask);
            vkCmdSetStencilWriteMask(Cb, Mask, S.WriteMask);
            vkCmdSetStencilReference(Cb, Mask, S.Ref);
        }
    }
    DynDetail::FaceValid = true;

    const bool IsTri =
        (Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST || Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP ||
         Topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN || Topology == VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY);
    const bool BiasOn = G.PolygonOffsetFill && IsTri;
    const float Clamp = ::SplatPortEngine::Renderer::Vulkan::GetCaps().DepthBiasClamp ? G.OffsetClamp : 0.0f;
    if (!DynDetail::DepthBiasValid || BiasOn != DynDetail::DepthBiasEnable) {
        vkCmdSetDepthBiasEnable(Cb, BiasOn ? VK_TRUE : VK_FALSE);
        DynDetail::DepthBiasValid = true;
        DynDetail::DepthBiasEnable = BiasOn;
    }
    if (!DynDetail::DepthBiasParamsValid || G.OffsetFactor != DynDetail::DepthBiasFactor ||
        Clamp != DynDetail::DepthBiasClamp || G.OffsetUnits != DynDetail::DepthBiasUnits) {
        vkCmdSetDepthBias(Cb, G.OffsetUnits, Clamp, G.OffsetFactor);
        DynDetail::DepthBiasParamsValid = true;
        DynDetail::DepthBiasFactor = G.OffsetFactor;
        DynDetail::DepthBiasClamp = Clamp;
        DynDetail::DepthBiasUnits = G.OffsetUnits;
    }
    if (!DynDetail::BlendValid || DynDetail::BlendConstants != G.BlendColor) {
        vkCmdSetBlendConstants(Cb, G.BlendColor.data());
        DynDetail::BlendConstants = G.BlendColor;
        DynDetail::BlendValid = true;
    }
    DynDetail::LastRegGen = StateRef.RegGeneration;
    DynDetail::LastTopology = Topology;
    DynDetail::LastRestart = IndexedRestart;
    DynDetail::LastStreamoutOnly = false;
    DynDetail::LastRenderArea = DynDetail::RenderArea;
    DynDetail::LastFbScale = Scale;
    DynDetail::FastValid = true;
    return true;
}

void ApplyFeedbackLoopState(VkCommandBuffer Cb, VkImageAspectFlags Aspects) {
    if (!::SplatPortEngine::Renderer::Vulkan::GetCaps().AttachmentFeedbackLoopDynamicState) return;
    if (!DynDetail::FeedbackValid || DynDetail::FeedbackAspects != Aspects) {
        vkCmdSetAttachmentFeedbackLoopEnableEXT(Cb, Aspects);
        DynDetail::FeedbackAspects = Aspects;
        DynDetail::FeedbackValid = true;
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
