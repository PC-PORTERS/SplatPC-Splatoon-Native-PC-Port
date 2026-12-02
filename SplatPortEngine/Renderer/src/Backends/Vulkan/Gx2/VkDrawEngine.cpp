#include "Gx2/RenderApi.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "ModRenderBridge.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {
void BindGraphicsPipelineCached(VkCommandBuffer Cb, VkPipeline Pipe);
void ResetDrawSubmitCounter();
void ResolveDrawAttachments(Program& Prog, std::array<VkFormat, 8>& OutColors,
                            std::array<VkPipelineColorBlendAttachmentState, 8>& OutBlend, VkFormat& OutDepth,
                            bool& OutStencil, uint32_t& OutUintMask, uint32_t& OutSintMask);
bool TryModPreDraw(uint8_t* Mem, uint32_t Prim, uint32_t Count, const std::array<VkFormat, 8>& Colors,
                   VkFormat DepthFmt, bool Stencil, bool StreamoutOnly, const std::array<uint32_t, 16>& VsUbAddrs,
                   const std::array<uint32_t, 16>& VsUbSizes, const std::array<uint32_t, 8>& ColorFmts);
void HandleModPostDraw(uint8_t* Mem, VkCommandBuffer Cb, uint32_t Prim, uint32_t Count,
                       const std::array<VkFormat, 8>& Colors, VkFormat DepthFmt, bool Stencil, bool StreamoutOnly,
                       const std::array<uint32_t, 16>& VsUbAddrs, const std::array<uint32_t, 16>& VsUbSizes,
                       const std::array<uint32_t, 8>& ColorFmts);
} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct VertexAttrBytes {
    uint32_t Location{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    uint32_t Stride{0};
    uint32_t Rate{0};
    uint32_t Divisor{1};
};

namespace DrawDetail {
unsigned SinceSubmit{0};
} // namespace DrawDetail

bool IssueDrawProgram(Program* Prog, uint8_t* Mem, uint32_t Prim, uint32_t Count, uint32_t FirstVertex,
                      const Internal::IndexStream& Indices) {
    ::SplatPortEngine::Renderer::Vulkan::CommandBatchScope Batch;
    auto& S = Internal::State();
    if (!Prog || !Prog->Valid) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip(Prog ? "prog_invalid" : "no_prog",
                                                                     Prog ? Prog->Id : 0u, Prim, Count, S.CurrentFboId);
        return false;
    }
    const bool StreamoutOnly =
        (Prog->Info[0].StreamoutMask != 0u) && (S.Regs[0xA2ACu] & 1u) && (S.Regs[0xA204u] & (1u << 22));
    if (!Internal::EnsureRendering(StreamoutOnly)) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("no_render_pass", Prog->Id, Prim, Count,
                                                                     S.CurrentFboId);
        return false;
    }

    const VkPrimitiveTopology Topology = Internal::PrimitiveToVk(Prim);
    std::array<VkFormat, 8> Colors{};
    std::array<VkPipelineColorBlendAttachmentState, 8> Blend{};
    uint32_t UintMask = 0, SintMask = 0;
    VkFormat DepthFmt = VK_FORMAT_UNDEFINED;
    bool Stencil = false;
    Internal::ResolveDrawAttachments(*Prog, Colors, Blend, DepthFmt, Stencil, UintMask, SintMask);

    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    if (Internal::CurrentDynamicSerial() != ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial())
        Internal::ResetCommandTracking();
    if (!Internal::ApplyDynamicState(Cb, Topology, Indices.Indexed && Indices.Restart)) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("dyn_state", Prog->Id, Prim, Count,
                                                                     S.CurrentFboId);
        return false;
    }
    uint64_t Epoch = Internal::CurrentTrackingEpoch();

    const uint32_t Loops = S.DrawFirstInstance ? S.DrawInstances : 1u;
    const bool HasModCallbacks = ModRenderBridge::HasActiveCallbacks();
    std::array<uint32_t, 16> VsUbAddrs{};
    std::array<uint32_t, 16> VsUbSizes{};
    std::array<uint32_t, 8> ColorFmts{};
    if (HasModCallbacks) {
        for (size_t U = 0; U < 16u; ++U) {
            VsUbAddrs[U] = S.UniformBlocks[0][U].Address;
            VsUbSizes[U] = S.UniformBlocks[0][U].Size;
        }
        for (size_t C = 0; C < 8u; ++C) ColorFmts[C] = uint32_t(Colors[C]);
    }

    bool Any = false;
    for (uint32_t I = 0; I < Loops; ++I) {
        S.InstanceUniform = S.DrawFirstInstance + I;
        if (FrameInterp::IsCapturing() || FrameInterp::IsReplaying()) {
            uint64_t Key = (uint64_t(Prog->Id) << 32) ^ (uint64_t(Prim) << 24) ^ Count;
            Key = Key * Utils::Fnv1a64Prime ^ (uint64_t(FirstVertex) << 32 | Indices.Count);
            Key = Key * Utils::Fnv1a64Prime ^ (uint64_t(S.Attrib[0].GuestAddr) << 32 | S.Attrib[1].GuestAddr);
            FrameInterp::BeginDrawUnit(Key, S.Raster.Blend);
            if (FrameInterp::IsReplaying() && !FrameInterp::IsReplayDrawKnown()) continue;
        }

        if (HasModCallbacks && I == 0 &&
            Internal::TryModPreDraw(Mem, Prim, Count, Colors, DepthFmt, Stencil, StreamoutOnly, VsUbAddrs, VsUbSizes,
                                    ColorFmts)) {
            Any = true;
            break;
        }

        std::array<VertexAttrBytes, 32> InputAttrs{};
        std::array<VkBuffer, 32> VbBuffers{};
        std::array<VkDeviceSize, 32> VbOffsets{};
        uint32_t InputCount = 0;
        Internal::BindVertexInputs(Mem, *Prog, InputCount, InputAttrs.data(), VbBuffers, VbOffsets);
        const VkPipeline Pipe = Internal::GetPipeline(*Prog, Topology, Colors, Blend, DepthFmt, Stencil, UintMask,
                                                      SintMask, InputCount, InputAttrs.data(), false);
        if (!Pipe) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("no_pipe", Prog->Id, Prim, Count,
                                                                         S.CurrentFboId);
            return Any;
        }

        Internal::StageDescriptors Sd{};
        if (!Internal::StageBuildUniformsAndTextures(Mem, *Prog, 0, Sd) ||
            !Internal::StageBuildUniformsAndTextures(Mem, *Prog, 1, Sd)) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("stage_desc", Prog->Id, Prim, Count,
                                                                         S.CurrentFboId);
            return Any;
        }
        if (Sd.ReadsActiveAttachment) Internal::EndRendering();
        if (!Internal::EnsureRendering(StreamoutOnly)) return Any;
        Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
        if (Internal::CurrentDynamicSerial() != ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial())
            Internal::ResetCommandTracking();
        if (Epoch != Internal::CurrentTrackingEpoch() &&
            !Internal::ApplyDynamicState(Cb, Topology, Indices.Indexed && Indices.Restart)) {
            return Any;
        }
        Epoch = Internal::CurrentTrackingEpoch();
        Internal::BindGraphicsPipelineCached(Cb, Pipe);
        if (!Internal::BindStageDescriptors(Cb, *Prog, Sd.Writes.data(), Sd.WriteCount)) return Any;
        Internal::BindPushInstance(Cb, Prog->Layout, int32_t(S.InstanceUniform));
        Internal::BindVertexStream(Cb, InputCount, VbBuffers.data(), VbOffsets.data());
        const uint32_t Instances = S.DrawFirstInstance ? 1u : S.DrawInstances;

        const bool HasStreamout = (S.Regs[0xA2ACu] & 1u) != 0u && Prog->Info[0].StreamoutMask != 0u;
        if (HasStreamout) {
            if (!Internal::DrawWithStreamout(Cb, Mem, *Prog, Topology, Indices.Indexed ? Indices.Count : Count,
                                             Instances, Indices, FirstVertex, false)) {
                return Any;
            }
        } else {
            if (Indices.Indexed) {
                Internal::BindIndexStream(Cb, Indices.Span.BufferHandle, Indices.Span.Offset, Indices.Type);
                vkCmdDrawIndexed(Cb, Indices.Count, Instances, 0, int32_t(FirstVertex), 0);
            } else {
                vkCmdDraw(Cb, Count, Instances, FirstVertex, 0);
            }
        }
        if (HasModCallbacks && I == 0) {
            Internal::HandleModPostDraw(Mem, Cb, Prim, Count, Colors, DepthFmt, Stencil, StreamoutOnly, VsUbAddrs,
                                        VsUbSizes, ColorFmts);
        }
        ++Internal::Counters().Draws;
        CountGpuDraw();
        FrameInterp::NoteFrameDraw();
        if (!StreamoutOnly) {
            for (unsigned A = 0; A < 8u; ++A) {
                if (S.Framebuffer.Colors[A] && Blend[A].colorWriteMask)
                    ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(S.Framebuffer.Colors[A]->Img);
            }
            if (S.Framebuffer.Depth && ((S.Raster.DepthTest && S.Raster.DepthWrite) || S.Raster.StencilTest))
                ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(S.Framebuffer.Depth->Img);
        }
        if (::SplatPortEngine::Renderer::Vulkan::DebugDiag::IsCaptureFrame()) {
            const auto* Cb0 = S.Framebuffer.Colors[0];
            const auto* Db = S.Framebuffer.Depth;
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSummary({S.CurrentFboId,
                                                                             Cb0 ? Cb0->Id : 0u,
                                                                             Cb0 ? Cb0->Gx2Format : 0u,
                                                                             Db ? Db->Id : 0u,
                                                                             Db ? Db->Gx2Format : 0u,
                                                                             Prog->Id,
                                                                             Prim,
                                                                             Count,
                                                                             S.Raster.Viewport[0],
                                                                             S.Raster.Viewport[1],
                                                                             S.Raster.Viewport[2],
                                                                             S.Raster.Viewport[3],
                                                                             S.Raster.ScissorTest,
                                                                             S.Raster.Scissor[0],
                                                                             S.Raster.Scissor[1],
                                                                             S.Raster.Scissor[2],
                                                                             S.Raster.Scissor[3],
                                                                             S.Raster.ClipUpperLeft,
                                                                             (S.Regs[0xA204u] & (1u << 19)) != 0u,
                                                                             S.Raster.DepthTest,
                                                                             S.Raster.DepthWrite,
                                                                             uint32_t(S.Raster.DepthFunc),
                                                                             S.Raster.Cull,
                                                                             uint32_t(S.Raster.CullFace),
                                                                             uint32_t(S.Raster.FrontFace),
                                                                             S.Raster.BlendMask,
                                                                             uint8_t(Blend[0].colorWriteMask),
                                                                             InputCount});
        }
        if (::SplatPortEngine::Renderer::Vulkan::DebugDiag::IsCaptureFrame()) {
            const auto* Cb0 = S.Framebuffer.Colors[0];
            const auto* Db = S.Framebuffer.Depth;
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSummary({S.CurrentFboId,
                                                                             Cb0 ? Cb0->Id : 0u,
                                                                             Cb0 ? Cb0->Gx2Format : 0u,
                                                                             Db ? Db->Id : 0u,
                                                                             Db ? Db->Gx2Format : 0u,
                                                                             Prog->Id,
                                                                             Prim,
                                                                             Count,
                                                                             S.Raster.Viewport[0],
                                                                             S.Raster.Viewport[1],
                                                                             S.Raster.Viewport[2],
                                                                             S.Raster.Viewport[3],
                                                                             S.Raster.ScissorTest,
                                                                             S.Raster.Scissor[0],
                                                                             S.Raster.Scissor[1],
                                                                             S.Raster.Scissor[2],
                                                                             S.Raster.Scissor[3],
                                                                             S.Raster.ClipUpperLeft,
                                                                             (S.Regs[0xA204u] & (1u << 19)) != 0u,
                                                                             S.Raster.DepthTest,
                                                                             S.Raster.DepthWrite,
                                                                             uint32_t(S.Raster.DepthFunc),
                                                                             S.Raster.Cull,
                                                                             uint32_t(S.Raster.CullFace),
                                                                             uint32_t(S.Raster.FrontFace),
                                                                             S.Raster.BlendMask,
                                                                             uint8_t(Blend[0].colorWriteMask),
                                                                             InputCount});
        }
        ::SplatPortEngine::Renderer::Vulkan::NoteGpuWrite();
        Any = true;
    }
    if (Any && ++DrawDetail::SinceSubmit >= 200u && !Internal::HasActiveQuerySegment() && !Internal::HasOpenQueries()) {
        DrawDetail::SinceSubmit = 0;
        ::SplatPortEngine::Renderer::Vulkan::SubmitCommands(false);
    }
    return Any;
}

void Internal::ResetDrawSubmitCounter() {
    DrawDetail::SinceSubmit = 0;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
