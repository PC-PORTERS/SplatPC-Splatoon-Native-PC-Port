#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

bool IssueDrawProgram(Program* Prog, uint8_t* Mem, uint32_t Prim, uint32_t Count, uint32_t FirstVertex,
                      const Internal::IndexStream& Indices);
void ResetIndexedCache();

namespace Internal {
void ResetZeroUboCache();
void ResetDrawSubmitCounter();

struct PipelineReqTemplate {
    Program* Prog{nullptr};
    uint32_t FboId{0};
    uint32_t DepthId{0};
    uint32_t TargetMasks{0};
    std::array<uint32_t, 8> ColorIds{};
    uint8_t BlendMask{0};
    bool Stencil{false};
    std::array<TargetBlendState, 8> TargetBlends{};
    std::array<uint8_t, 8> ColorMasks{};
    std::array<VkFormat, 8> Colors{};
    std::array<VkPipelineColorBlendAttachmentState, 8> BlendStates{};
    VkFormat Depth{VK_FORMAT_UNDEFINED};
    uint32_t UintMask{0};
    uint32_t SintMask{0};
};

namespace AttachmentDetail {
PipelineReqTemplate ReqTpl{};
} // namespace AttachmentDetail

void ResolveDrawAttachments(Program& Prog, std::array<VkFormat, 8>& OutColors,
                            std::array<VkPipelineColorBlendAttachmentState, 8>& OutBlend, VkFormat& OutDepth,
                            bool& OutStencil, uint32_t& OutUintMask, uint32_t& OutSintMask) {
    const auto& S = State();
    auto& Tpl = AttachmentDetail::ReqTpl;
    const uint32_t DepthId = S.Framebuffer.Depth ? S.Framebuffer.Depth->Id : 0u;
    const VkFormat DepthFmt = S.Framebuffer.Depth ? S.Framebuffer.Depth->Format : VK_FORMAT_UNDEFINED;
    const bool Stencil = S.Framebuffer.Depth && S.Framebuffer.Depth->Stencil;
    std::array<uint32_t, 8> ColorIds{};
    for (unsigned I = 0u; I < 8u; ++I) {
        if (S.Framebuffer.Colors[I]) ColorIds[I] = S.Framebuffer.Colors[I]->Id;
    }
    const bool Match = Tpl.Prog == &Prog && Tpl.FboId == S.CurrentFboId && Tpl.DepthId == DepthId &&
                       Tpl.Depth == DepthFmt && Tpl.Stencil == Stencil && Tpl.TargetMasks == S.TargetMasks &&
                       Tpl.ColorIds == ColorIds && Tpl.BlendMask == S.Raster.BlendMask &&
                       Tpl.ColorMasks == S.Raster.ColorMask &&
                       (!S.Raster.BlendMask || Tpl.TargetBlends == S.Raster.TargetBlends);
    if (Match) {
        OutColors = Tpl.Colors;
        OutBlend = Tpl.BlendStates;
        OutDepth = Tpl.Depth;
        OutStencil = Tpl.Stencil;
        OutUintMask = Tpl.UintMask;
        OutSintMask = Tpl.SintMask;
        return;
    }
    OutUintMask = OutSintMask = 0u;
    OutColors.fill(VK_FORMAT_UNDEFINED);
    OutBlend = {};
    const uint32_t Outputs = Prog.Info[1].Vk.PixelOutputs;
    for (unsigned I = 0u; I < 8u; ++I) {
        ColorTarget* T = S.Framebuffer.Colors[I];
        OutColors[I] = T ? T->Fmt.Attachment : VK_FORMAT_UNDEFINED;
        if (!T) continue;
        if (T->Fmt.Integer && ((Outputs >> I) & 1u)) {
            if (IsSignedIntVkFormat(T->Fmt.Attachment) || (T->Gx2Format & 0xF00u) == 0x300u)
                OutSintMask |= 1u << I;
            else
                OutUintMask |= 1u << I;
        }
        auto& B = OutBlend[I];
        const bool TargetBlend = ((S.Raster.BlendMask >> I) & 1u) != 0u;
        B.blendEnable = (TargetBlend && !T->Fmt.Integer &&
                         ::SplatPortEngine::Renderer::Vulkan::FormatSupports(
                             T->Fmt.Attachment, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT))
                            ? VK_TRUE
                            : VK_FALSE;
        if (B.blendEnable) {
            const auto& TB = S.Raster.TargetBlends[I];
            B.srcColorBlendFactor = TB.SrcRgb;
            B.dstColorBlendFactor = TB.DstRgb;
            B.colorBlendOp = TB.EqRgb;
            B.srcAlphaBlendFactor = TB.SrcAlpha;
            B.dstAlphaBlendFactor = TB.DstAlpha;
            B.alphaBlendOp = TB.EqAlpha;
        }
        B.colorWriteMask = ((Outputs >> I) & 1u) ? S.Raster.ColorMask[I] : 0u;
    }
    OutDepth = DepthFmt;
    OutStencil = Stencil;
    Tpl = {&Prog,
           S.CurrentFboId,
           DepthId,
           S.TargetMasks,
           ColorIds,
           S.Raster.BlendMask,
           Stencil,
           S.Raster.TargetBlends,
           S.Raster.ColorMask,
           OutColors,
           OutBlend,
           DepthFmt,
           OutUintMask,
           OutSintMask};
}
} // namespace Internal

void DrawArrays(uint32_t PrimType, uint32_t Count, uint32_t FirstVertex, uint8_t* Mem, uint32_t Instances,
                uint32_t FirstInstance) {
    PerfScope Scope(PerfSlot::Draw);
    auto& S = Internal::State();
    if (!S.ConditionalDraw || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || !Count || !Instances) return;
    S.DrawInstances = Instances;
    S.DrawFirstInstance = FirstInstance;
    S.InstanceUniform = FirstInstance;
    S.SingleInstanceFetch = (FirstInstance != 0u);
    S.Regs[0x2256u] = PrimType & 31u;

    Internal::IndexStream Indices{};
    const unsigned Mode = PrimType & 31u;
    if (Mode == 0x13u || Mode == 0x14u || Mode == 0x0Du) {
        std::vector<uint32_t> Expanded;
        if (Mode == 0x0Du) {
            for (uint32_t V = 0; V < Count; ++V) Expanded.push_back(V);
            if (Count > 1u) Expanded.push_back(0);
        } else {
            for (uint32_t V = 0; V + 3u < Count; V += (Mode == 0x13u ? 4u : 2u)) {
                if (Mode == 0x13u)
                    Expanded.insert(Expanded.end(), {V, V + 1u, V + 2u, V + 3u});
                else
                    Expanded.insert(Expanded.end(), {V, V + 1u, V + 3u, V + 2u});
            }
        }
        if (Expanded.empty()) return;
        Indices.Indexed = true;
        Indices.Count = uint32_t(Expanded.size());
        Indices.Type = VK_INDEX_TYPE_UINT32;
        Indices.Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Expanded.size() * 4u, 16);
        if (!Indices.Span.Data) return;
        std::memcpy(Indices.Span.Data, Expanded.data(), Expanded.size() * 4u);
    }
    IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Count, FirstVertex, Indices);
}

void Internal::ShutdownDrawEngine() {
    AttachmentDetail::ReqTpl = {};
    ResetIndexedCache();
    ResetDrawSubmitCounter();
    ShutdownAliasStaging();
    ResetZeroUboCache();
    ShutdownDescriptorPools();
    ShutdownVertexBuffers();
    ShutdownStreamouts();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
