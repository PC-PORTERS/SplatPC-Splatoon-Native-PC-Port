#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkGpuProfile.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void ResetDynamicTrackingState(bool StreamoutOnlyFlag, const VkRect2D& Area);
void ResetDynamicCaches();

namespace InstanceDetail {
bool Rendering{false};
bool StreamoutOnly{false};
uint8_t ActiveColorWrittenMask{0};
bool ActiveDepthWritten{false};
FramebufferState ActiveFb{};
VkRect2D RenderArea{};
uint64_t DynamicSerial{0};
uint64_t TrackingEpoch{0};
VkPipeline BoundPipeline{VK_NULL_HANDLE};
VkPipelineLayout BoundLayout{VK_NULL_HANDLE};

int32_t BoundInstance{INT32_MIN};
uint32_t BoundVertexCount{0};
std::array<VkBuffer, 32> BoundVertexBuffers{};
std::array<VkDeviceSize, 32> BoundVertexOffsets{};
VkBuffer BoundIndexBuffer{VK_NULL_HANDLE};
VkDeviceSize BoundIndexOffset{0};
VkIndexType BoundIndexType{VK_INDEX_TYPE_MAX_ENUM};
} // namespace InstanceDetail

bool IsRenderingActive() {
    return InstanceDetail::Rendering;
}
bool ActiveRenderingMatches(const FramebufferState& Fb, bool StreamoutOnly) {
    return InstanceDetail::Rendering && InstanceDetail::ActiveFb == Fb &&
           InstanceDetail::StreamoutOnly == StreamoutOnly;
}
VkRect2D GetRenderArea() {
    return InstanceDetail::RenderArea;
}
uint64_t CurrentTrackingEpoch() {
    return InstanceDetail::TrackingEpoch;
}
uint64_t CurrentDynamicSerial() {
    return InstanceDetail::DynamicSerial;
}

void ResetCommandTracking() {
    ++InstanceDetail::TrackingEpoch;
    InstanceDetail::DynamicSerial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    InstanceDetail::BoundPipeline = VK_NULL_HANDLE;
    InstanceDetail::BoundLayout = VK_NULL_HANDLE;
    InstanceDetail::BoundInstance = INT32_MIN;
    InstanceDetail::BoundVertexCount = 0;
    InstanceDetail::BoundIndexBuffer = VK_NULL_HANDLE;
    ResetDynamicCaches();
}

void EndRendering() {
    if (!InstanceDetail::Rendering) return;
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    QueryRenderingEnd(Cb);
    vkCmdEndRendering(Cb);
    ::SplatPortEngine::Renderer::Vulkan::EndGpuPass(Cb);
    InstanceDetail::Rendering = false;
    RecordEndedRenderPassWrites(InstanceDetail::ActiveFb, InstanceDetail::ActiveColorWrittenMask,
                                InstanceDetail::ActiveDepthWritten, InstanceDetail::StreamoutOnly);
    InstanceDetail::ActiveColorWrittenMask = 0u;
    InstanceDetail::ActiveDepthWritten = false;
}

void NoteActiveRenderPassWrite(uint8_t ColorMask, bool DepthWritten) {
    InstanceDetail::ActiveColorWrittenMask |= ColorMask;
    InstanceDetail::ActiveDepthWritten = InstanceDetail::ActiveDepthWritten || DepthWritten;
}

uint8_t ActiveRenderPassColorWriteMask() {
    return InstanceDetail::ActiveColorWrittenMask;
}

bool ActiveRenderPassDepthWritten() {
    return InstanceDetail::ActiveDepthWritten;
}

void BeforeSubmit() {
    EndRendering();
    InstanceDetail::DynamicSerial = 0;
}

bool EnsureRendering(bool StreamoutOnly) {
    const auto& S = State();
    if (!S.Framebuffer.Valid && !StreamoutOnly) return false;
    if (ActiveRenderingMatches(S.Framebuffer, StreamoutOnly)) {
        return true;
    }
    EndRendering();
    if (InstanceDetail::StreamoutOnly != StreamoutOnly) ResetCommandTracking();

    const auto& Fb = S.Framebuffer;
    uint32_t W = UINT32_MAX, H = UINT32_MAX;
    for (ColorTarget* T : Fb.Colors) {
        if (!T) continue;
        if (!(T->Img.Desc.Usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) return false;
        W = std::min(W, T->Img.Desc.Width);
        H = std::min(H, T->Img.Desc.Height);
    }
    if (Fb.Depth) {
        W = std::min(W, Fb.Depth->Img.Desc.Width);
        H = std::min(H, Fb.Depth->Img.Desc.Height);
    }
    if (W == UINT32_MAX && StreamoutOnly) W = H = 1u;
    if (W == UINT32_MAX || !W || !H) return false;

    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    if (InstanceDetail::DynamicSerial != ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial())
        ResetCommandTracking();
    PrepareRenderPassTargetHazards(Fb, StreamoutOnly);

    VkRenderingAttachmentInfo Colors[8]{};
    uint8_t ClearedColorMask = 0u;
    bool ClearedDepth = false;
    for (unsigned I = 0; I < 8u; ++I) {
        Colors[I].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        if (!Fb.Colors[I]) continue;
        ::SplatPortEngine::Renderer::Vulkan::ImageViewDesc V{};
        V.Type = VK_IMAGE_VIEW_TYPE_2D;
        V.Format = Fb.Colors[I]->Fmt.Attachment;
        Colors[I].imageView = ::SplatPortEngine::Renderer::Vulkan::GetImageView(Fb.Colors[I]->Img, V);
        Colors[I].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        if (Fb.Colors[I]->PendingClear) {
            Colors[I].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            Colors[I].clearValue.color = Fb.Colors[I]->PendingClearColor;
            Fb.Colors[I]->PendingClear = false;
            ++Fb.Colors[I]->Img.ContentGeneration;
            ClearedColorMask |= static_cast<uint8_t>(1u << I);
        } else {
            Colors[I].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        }
        Colors[I].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingAttachmentInfo Depth{}, Stencil{};
    Depth.sType = Stencil.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    if (Fb.Depth) {
        ::SplatPortEngine::Renderer::Vulkan::ImageViewDesc V{};
        V.Type = VK_IMAGE_VIEW_TYPE_2D;
        V.Aspect = Fb.Depth->Img.Aspect;
        Depth.imageView = ::SplatPortEngine::Renderer::Vulkan::GetImageView(Fb.Depth->Img, V);
        Depth.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        if (Fb.Depth->PendingDepthClear) {
            Depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            Depth.clearValue.depthStencil.depth = Fb.Depth->PendingClearDepth;
            Fb.Depth->PendingDepthClear = false;
            ClearedDepth = true;
        } else {
            Depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        }
        Depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        if (Fb.Depth->Stencil) {
            Stencil = Depth;
            if (Fb.Depth->PendingStencilClear) {
                Stencil.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                Stencil.clearValue.depthStencil.stencil = Fb.Depth->PendingClearStencil;
                Fb.Depth->PendingStencilClear = false;
                ClearedDepth = true;
            } else {
                Stencil.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            }
            Stencil.clearValue.depthStencil.depth = Depth.clearValue.depthStencil.depth;
        }
        if (ClearedDepth) ++Fb.Depth->Img.ContentGeneration;
    }

    VkRenderingInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    Info.renderArea = {{0, 0}, {W, H}};
    Info.layerCount = 1;
    Info.colorAttachmentCount = StreamoutOnly ? 0u : 8u;
    Info.pColorAttachments = StreamoutOnly ? nullptr : Colors;
    Info.pDepthAttachment = (Fb.Depth && !StreamoutOnly) ? &Depth : nullptr;
    Info.pStencilAttachment = (Fb.Depth && Fb.Depth->Stencil && !StreamoutOnly) ? &Stencil : nullptr;

    ::SplatPortEngine::Renderer::Vulkan::BeginGpuPass(
        Cb, S.CurrentFboId, static_cast<uint16_t>(std::min<uint32_t>(W, 0xFFFFu)),
        static_cast<uint16_t>(std::min<uint32_t>(H, 0xFFFFu)), Fb.DepthOnly);
    vkCmdBeginRendering(Cb, &Info);
    InstanceDetail::Rendering = true;
    InstanceDetail::StreamoutOnly = StreamoutOnly;
    InstanceDetail::ActiveColorWrittenMask = ClearedColorMask;
    InstanceDetail::ActiveDepthWritten = ClearedDepth;
    InstanceDetail::ActiveFb = Fb;
    InstanceDetail::RenderArea = Info.renderArea;
    ResetDynamicTrackingState(StreamoutOnly, Info.renderArea);
    ++Counters().RenderingInstances;
    QueryRenderingBegin(Cb);
    return true;
}

void BindPushInstance(VkCommandBuffer Cb, VkPipelineLayout Layout, int32_t Instance) {
    if (Layout != InstanceDetail::BoundLayout || Instance != InstanceDetail::BoundInstance) {
        vkCmdPushConstants(Cb, Layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 4, &Instance);
        InstanceDetail::BoundLayout = Layout;
        InstanceDetail::BoundInstance = Instance;
    }
}

void BindVertexStream(VkCommandBuffer Cb, uint32_t Count, const VkBuffer* Buffers, const VkDeviceSize* Offsets) {
    if (!Count) return;
    if (Count != InstanceDetail::BoundVertexCount ||
        std::memcmp(Buffers, InstanceDetail::BoundVertexBuffers.data(), Count * sizeof(VkBuffer)) != 0 ||
        std::memcmp(Offsets, InstanceDetail::BoundVertexOffsets.data(), Count * sizeof(VkDeviceSize)) != 0) {
        vkCmdBindVertexBuffers(Cb, 0, Count, Buffers, Offsets);
        InstanceDetail::BoundVertexCount = Count;
        std::memcpy(InstanceDetail::BoundVertexBuffers.data(), Buffers, Count * sizeof(VkBuffer));
        std::memcpy(InstanceDetail::BoundVertexOffsets.data(), Offsets, Count * sizeof(VkDeviceSize));
    }
}

void BindIndexStream(VkCommandBuffer Cb, VkBuffer Buffer, VkDeviceSize Offset, VkIndexType Type) {
    if (Buffer != InstanceDetail::BoundIndexBuffer || Offset != InstanceDetail::BoundIndexOffset ||
        Type != InstanceDetail::BoundIndexType) {
        vkCmdBindIndexBuffer(Cb, Buffer, Offset, Type);
        InstanceDetail::BoundIndexBuffer = Buffer;
        InstanceDetail::BoundIndexOffset = Offset;
        InstanceDetail::BoundIndexType = Type;
    }
}

void BindGraphicsPipelineCached(VkCommandBuffer Cb, VkPipeline Pipe) {
    if (Pipe != InstanceDetail::BoundPipeline) {
        vkCmdBindPipeline(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipe);
        InstanceDetail::BoundPipeline = Pipe;
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
