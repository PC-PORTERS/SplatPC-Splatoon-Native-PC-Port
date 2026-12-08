#include "Gx2/RenderApi.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "ModRenderBridge.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkContinuedDraw.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkGpuProfile.hpp"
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

using VertexAttrBytes = Internal::VertexAttrInput;

namespace DrawDetail {
unsigned SinceSubmit{0};
Internal::ContinuedDrawState LastDraw{};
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
    if (!S.Framebuffer.Valid) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("no_render_pass", Prog->Id, Prim, Count,
                                                                     S.CurrentFboId);
        return false;
    }
    if (!StreamoutOnly && (S.Raster.Viewport[2] <= 0 || S.Raster.Viewport[3] <= 0)) {
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("dyn_state", Prog->Id, Prim, Count,
                                                                     S.CurrentFboId);
        return false;
    }

    const VkPrimitiveTopology Topology = Internal::PrimitiveToVk(Prim);
    auto& Prev = DrawDetail::LastDraw;
    const bool SameAttachmentMeta = Prev.MatchesAttachmentMeta(S, Prog, Topology, StreamoutOnly);
    std::array<VkFormat, 8> LocalColors;
    std::array<VkPipelineColorBlendAttachmentState, 8> LocalBlend;
    uint32_t UintMask = 0, SintMask = 0;
    VkFormat DepthFmt = VK_FORMAT_UNDEFINED;
    bool Stencil = false;
    if (SameAttachmentMeta) {
        DepthFmt = Prev.DepthFmt;
        Stencil = Prev.Stencil;
        UintMask = Prev.UintMask;
        SintMask = Prev.SintMask;
    } else {
        Internal::ResolveDrawAttachments(*Prog, LocalColors, LocalBlend, DepthFmt, Stencil, UintMask, SintMask);
    }
    const auto& Colors = SameAttachmentMeta ? Prev.PipeColors : LocalColors;
    const auto& Blend = SameAttachmentMeta ? Prev.PipeBlend : LocalBlend;

    VkCommandBuffer Cb = VK_NULL_HANDLE;
    uint64_t Epoch = UINT64_MAX;

    const uint32_t Loops = S.DrawFirstInstance ? S.DrawInstances : 1u;
    const bool HasModCallbacks = ModRenderBridge::HasActiveCallbacks();
    std::array<uint32_t, 16> VsUbAddrs, VsUbSizes;
    std::array<uint32_t, 8> ColorFmts;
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
            Prev.Valid = false;
            Any = true;
            break;
        }

        std::array<VertexAttrBytes, 32> InputAttrs;
        std::array<VkBuffer, 32> VbBuffers;
        std::array<VkDeviceSize, 32> VbOffsets;
        uint32_t InputCount = 0;
        Internal::BindVertexInputs(Mem, *Prog, InputCount, InputAttrs.data(), VbBuffers, VbOffsets);
        const bool SamePipe = SameAttachmentMeta && Prev.MatchesVertexLayout(InputCount, InputAttrs.data());
        if (!SamePipe && (UintMask != 0u || SintMask != 0u) && Prog->PsSource.empty()) {
            Internal::EnsureProgramPixelGlsl(Mem, *Prog);
        }
        const VkPipeline Pipe = SamePipe
                                    ? Prev.Pipe
                                    : Internal::GetPipeline(*Prog, Topology, Colors, Blend, DepthFmt, Stencil, UintMask,
                                                            SintMask, InputCount, InputAttrs.data(), false);
        if (!Pipe) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("no_pipe", Prog->Id, Prim, Count,
                                                                         S.CurrentFboId);
            return Any;
        }
        static thread_local Internal::StageDescriptors Sd;
        if (!Internal::StageBuildUniformsAndTextures(Mem, *Prog, 0, Sd) ||
            !Internal::StageBuildUniformsAndTextures(Mem, *Prog, 1, Sd)) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSkip("stage_desc", Prog->Id, Prim, Count,
                                                                         S.CurrentFboId);
            return Any;
        }
        const bool HasStreamout = (S.Regs[0xA2ACu] & 1u) != 0u && Prog->Info[0].StreamoutMask != 0u;
        const bool IndexedRestart = Indices.Indexed && Indices.Restart;
        const uint64_t RecSerial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
        const uint64_t ImgWriteGen = ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration();
        const bool ContinuedDraw =
            SamePipe && !HasStreamout && !HasModCallbacks && Prev.FeedbackAspects == 0u && Prev.Serial == RecSerial &&
            Prev.Mem == Mem && Prev.Restart == IndexedRestart && Sd.TexBuildId[0] != 0u && Sd.TexBuildId[1] != 0u &&
            Prev.TexBuildId == Sd.TexBuildId && Prev.ImgWriteGen == ImgWriteGen &&
            Prev.DynEpoch == Internal::CurrentTrackingEpoch() && Internal::CurrentDynamicSerial() == RecSerial &&
            Internal::IsRenderingActive() && !::SplatPortEngine::Renderer::Vulkan::IsGpuDirty();

        VkImageAspectFlags FeedbackAspects = 0u;
        if (ContinuedDraw) {
            Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
            Epoch = Prev.DynEpoch;
            if (Prev.DynRegGen != S.RegGeneration && !Internal::ApplyDynamicState(Cb, Topology, IndexedRestart))
                return Any;
        } else {
            Prev.Valid = false;
            Internal::SyncDrawTextureHazards(Sd.ReadImages.data(), Sd.ReadStages.data(), Sd.ReadImageCount,
                                             StreamoutOnly, FeedbackAspects);
            if (!Internal::EnsureRendering(StreamoutOnly)) return Any;
            Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
            if (Internal::CurrentDynamicSerial() != RecSerial) Internal::ResetCommandTracking();
            if (Epoch != Internal::CurrentTrackingEpoch() && !Internal::ApplyDynamicState(Cb, Topology, IndexedRestart))
                return Any;
            Epoch = Internal::CurrentTrackingEpoch();
            if (!StreamoutOnly) Internal::ApplyFeedbackLoopState(Cb, FeedbackAspects);
            Internal::BindGraphicsPipelineCached(Cb, Pipe);
        }
        if (!(ContinuedDraw && Prog->Push && Sd.StageBuildId[0] != 0u && Sd.StageBuildId[1] != 0u &&
              Prev.StageBuildId == Sd.StageBuildId)) {
            if (!Internal::BindStageDescriptors(Cb, *Prog, Sd)) {
                Prev.Valid = false;
                return Any;
            }
        }
        if (!(ContinuedDraw && Prev.InstUniform == int32_t(S.InstanceUniform)))
            Internal::BindPushInstance(Cb, Prog->Layout, int32_t(S.InstanceUniform));
        const bool SameVb = ContinuedDraw && Prev.MatchesVertexBuffers(InputCount, VbBuffers.data(), VbOffsets.data());
        if (!SameVb) Internal::BindVertexStream(Cb, InputCount, VbBuffers.data(), VbOffsets.data());
        const uint32_t Instances = S.DrawFirstInstance ? 1u : S.DrawInstances;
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
        ::SplatPortEngine::Renderer::Vulkan::CountGpuPassDraw();
        FrameInterp::NoteFrameDraw();
        if (!StreamoutOnly) {
            uint8_t ColorMask = 0u;
            for (unsigned A = 0; A < 8u; ++A) {
                if (S.Framebuffer.Colors[A] && Blend[A].colorWriteMask) {
                    ColorMask |= static_cast<uint8_t>(1u << A);
                    ++S.Framebuffer.Colors[A]->Img.ContentGeneration;
                }
            }
            const bool DepthWritten =
                S.Framebuffer.Depth && ((S.Raster.DepthTest && S.Raster.DepthWrite) || S.Raster.StencilTest);
            if (DepthWritten) ++S.Framebuffer.Depth->Img.ContentGeneration;
            Internal::NoteActiveRenderPassWrite(ColorMask, DepthWritten);
        }
        if (S.Raster.LogicOp != 0xCCu) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteLogicOp(
                Prog->Id, S.Raster.LogicOp, ::SplatPortEngine::Renderer::Vulkan::GetCaps().LogicOp, S.CurrentFboId);
        }
        if (::SplatPortEngine::Renderer::Vulkan::DebugDiag::IsCaptureFrame()) {
            Internal::CaptureDrawDebugSummary(S, *Prog, Prim, Count, Blend, InputCount);
        }
        if (StreamoutOnly || HasStreamout) {
            Prev.Valid = false;
            ::SplatPortEngine::Renderer::Vulkan::NoteGpuWrite(VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT,
                                                              VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT);
        } else {
            Prev.Record(S, Prog, Mem, Topology, IndexedRestart, Stencil, RecSerial, Epoch, ImgWriteGen, Colors, Blend,
                        DepthFmt, UintMask, SintMask, Pipe, InputCount, InputAttrs.data(), VbBuffers.data(),
                        VbOffsets.data(), Sd, FeedbackAspects, SameAttachmentMeta, SamePipe, SameVb);
        }
        Any = true;
    }
    if (Any && ++DrawDetail::SinceSubmit >= 2048u && !Internal::HasActiveQuerySegment() &&
        !Internal::HasOpenQueries() && (!Internal::IsRenderingActive() || DrawDetail::SinceSubmit >= 4096u)) {
        DrawDetail::SinceSubmit = 0;
        DrawDetail::LastDraw.Valid = false;
        ::SplatPortEngine::Renderer::Vulkan::SubmitCommands(false);
    }
    return Any;
}

void Internal::ResetDrawSubmitCounter() {
    DrawDetail::SinceSubmit = 0;
    DrawDetail::LastDraw.Valid = false;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
