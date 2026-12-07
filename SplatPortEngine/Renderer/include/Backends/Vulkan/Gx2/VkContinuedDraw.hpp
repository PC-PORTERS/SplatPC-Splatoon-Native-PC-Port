#pragma once

#include "Backends/Vulkan/Gx2/VkVertexInputMemo.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"

#include <array>
#include <cstdint>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct ContinuedDrawState {
    bool Valid{false};
    bool StreamoutOnly{false};
    bool Restart{false};
    bool Stencil{false};
    Program* Prog{nullptr};
    const uint8_t* Mem{nullptr};
    VkPrimitiveTopology Topology{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    uint64_t RegGen{0};
    uint64_t Serial{0};
    uint64_t DynEpoch{0};
    uint64_t DynRegGen{0};
    uint64_t ImgWriteGen{0};
    uint32_t TargetMasks{0};
    std::array<ColorTarget*, 8> Colors{};
    DepthTarget* Depth{nullptr};
    std::array<VkFormat, 8> PipeColors{};
    std::array<VkPipelineColorBlendAttachmentState, 8> PipeBlend{};
    VkFormat DepthFmt{VK_FORMAT_UNDEFINED};
    uint32_t UintMask{0};
    uint32_t SintMask{0};
    VkPipeline Pipe{VK_NULL_HANDLE};
    uint32_t InputCount{0};
    std::array<VertexAttrInput, 32> InputAttrs{};
    std::array<VkBuffer, 32> VbBuffers{};
    std::array<VkDeviceSize, 32> VbOffsets{};
    std::array<uint64_t, 2> TexBuildId{0, 0};
    std::array<uint64_t, 2> StageBuildId{0, 0};
    int32_t InstUniform{0};
    VkImageAspectFlags FeedbackAspects{0};

    [[nodiscard]] bool MatchesAttachmentMeta(const RenderState& S, const Program* P, VkPrimitiveTopology Top,
                                             bool SoOnly) const {
        return Valid && Prog == P && Topology == Top && RegGen == S.PipelineRegGen && TargetMasks == S.TargetMasks &&
               Colors == S.Framebuffer.Colors && Depth == S.Framebuffer.Depth && !StreamoutOnly && !SoOnly;
    }

    [[nodiscard]] bool MatchesVertexLayout(uint32_t Count, const VertexAttrInput* Attrs) const {
        return Count == InputCount &&
               (Count == 0u || std::memcmp(Attrs, InputAttrs.data(), Count * sizeof(VertexAttrInput)) == 0);
    }

    [[nodiscard]] bool MatchesVertexBuffers(uint32_t Count, const VkBuffer* Bufs, const VkDeviceSize* Offs) const {
        return Count == InputCount &&
               (Count == 0u || (std::memcmp(Bufs, VbBuffers.data(), Count * sizeof(VkBuffer)) == 0 &&
                                std::memcmp(Offs, VbOffsets.data(), Count * sizeof(VkDeviceSize)) == 0));
    }

    void Record(const RenderState& S, Program* P, const uint8_t* MemPtr, VkPrimitiveTopology Top, bool RestartFlag,
                bool StencilFlag, uint64_t RecSerial, uint64_t Epoch, uint64_t ImgGen,
                const std::array<VkFormat, 8>& Cfmts, const std::array<VkPipelineColorBlendAttachmentState, 8>& Cblend,
                VkFormat Dfmt, uint32_t Umask, uint32_t Smask, VkPipeline Pipeline, uint32_t InCount,
                const VertexAttrInput* InAttrs, const VkBuffer* VbBufs, const VkDeviceSize* VbOffs,
                const StageDescriptors& Sd, VkImageAspectFlags FbAspects, bool SameMeta, bool SamePipe, bool SameVb) {
        Valid = true;
        StreamoutOnly = false;
        Restart = RestartFlag;
        Stencil = StencilFlag;
        Prog = P;
        Mem = MemPtr;
        Topology = Top;
        RegGen = S.PipelineRegGen;
        Serial = RecSerial;
        DynEpoch = Epoch;
        DynRegGen = S.RegGeneration;
        ImgWriteGen = ImgGen;
        TargetMasks = S.TargetMasks;
        Colors = S.Framebuffer.Colors;
        Depth = S.Framebuffer.Depth;
        if (!SameMeta) {
            PipeColors = Cfmts;
            PipeBlend = Cblend;
            DepthFmt = Dfmt;
            UintMask = Umask;
            SintMask = Smask;
        }
        if (!SamePipe) {
            Pipe = Pipeline;
            InputCount = InCount;
            if (InCount) std::memcpy(InputAttrs.data(), InAttrs, InCount * sizeof(VertexAttrInput));
        }
        if (InCount && !SameVb) {
            std::memcpy(VbBuffers.data(), VbBufs, InCount * sizeof(VkBuffer));
            std::memcpy(VbOffsets.data(), VbOffs, InCount * sizeof(VkDeviceSize));
        }
        TexBuildId = Sd.TexBuildId;
        StageBuildId = Sd.StageBuildId;
        InstUniform = int32_t(S.InstanceUniform);
        FeedbackAspects = FbAspects;
    }
};

inline void CaptureDrawDebugSummary(const RenderState& S, const Program& Prog, uint32_t Prim, uint32_t Count,
                                    const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend,
                                    uint32_t InputCount) {
    const auto* Cb0 = S.Framebuffer.Colors[0];
    const auto* Db = S.Framebuffer.Depth;
    ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDrawSummary({S.CurrentFboId,
                                                                     Cb0 ? Cb0->Id : 0u,
                                                                     Cb0 ? Cb0->Gx2Format : 0u,
                                                                     Db ? Db->Id : 0u,
                                                                     Db ? Db->Gx2Format : 0u,
                                                                     Prog.Id,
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
                                                                     InputCount,
                                                                     S.Raster.LogicOp});
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
