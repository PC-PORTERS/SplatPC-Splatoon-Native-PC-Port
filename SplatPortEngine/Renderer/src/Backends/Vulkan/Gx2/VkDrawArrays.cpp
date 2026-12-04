#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstring>
#include <unordered_map>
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

struct CachedArrayIndices {
    ::SplatPortEngine::Renderer::Vulkan::SlabAlloc Slab{};
    uint32_t IndexCount{0};
    VkDeviceSize Bytes{0};
    VkIndexType Type{VK_INDEX_TYPE_UINT16};
    uint64_t LastSerial{0};
};

struct ArrayMruSlot {
    uint64_t Key{0};
    CachedArrayIndices* Entry{nullptr};
};

std::unordered_map<uint64_t, CachedArrayIndices> ArraySpans;
std::array<ArrayMruSlot, 32> ArrayMru{};

template <typename IndexT>
static void FillExpandedArrayIndices(unsigned Mode, uint32_t Count, std::vector<IndexT>& Out) {
    Out.clear();
    if (Mode == 0x0Du) {
        Out.reserve(Count + (Count > 1u ? 1u : 0u));
        for (uint32_t V = 0; V < Count; ++V) Out.push_back(static_cast<IndexT>(V));
        if (Count > 1u) Out.push_back(0);
    } else {
        const uint32_t Step = (Mode == 0x13u) ? 4u : 2u;
        Out.reserve(Count >= 4u ? ((Count - (Mode == 0x13u ? 0u : 2u)) / Step) * 4u : 0u);
        for (uint32_t V = 0; V + 3u < Count; V += Step) {
            const uint32_t A = (Mode == 0x13u) ? V + 2u : V + 3u, B = (Mode == 0x13u) ? V + 3u : V + 2u;
            Out.push_back(static_cast<IndexT>(V));
            Out.push_back(static_cast<IndexT>(V + 1u));
            Out.push_back(static_cast<IndexT>(A));
            Out.push_back(static_cast<IndexT>(B));
        }
    }
}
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
        namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
        const uint64_t Key = (uint64_t(Mode) << 32) | Count;
        const size_t Slot = ((Mode * 2654435761u) ^ Count) & (Internal::AttachmentDetail::ArrayMru.size() - 1u);
        auto& Mru = Internal::AttachmentDetail::ArrayMru[Slot];
        auto* Cached = (Mru.Entry && Mru.Key == Key) ? Mru.Entry : nullptr;
        if (!Cached) {
            if (const auto It = Internal::AttachmentDetail::ArraySpans.find(Key);
                It != Internal::AttachmentDetail::ArraySpans.end()) {
                Cached = &It->second;
                Mru = {Key, Cached};
            }
        }
        const uint64_t Serial = Vk::GetRecordingSerial();
        if (Cached) {
            Cached->LastSerial = Serial;
            Indices.Indexed = true;
            Indices.Count = Cached->IndexCount;
            Indices.Type = Cached->Type;
            Indices.Span = {Cached->Slab.Buffer, Cached->Slab.Offset, Cached->Bytes, nullptr, UINT64_MAX};
        } else {
            const bool UseU16 = (Count <= 65536u);
            static thread_local std::vector<uint16_t> Tmp16;
            static thread_local std::vector<uint32_t> Tmp32;
            const void* SrcData = nullptr;
            uint32_t ExpandedCount = 0u;
            if (UseU16) {
                Internal::AttachmentDetail::FillExpandedArrayIndices(Mode, Count, Tmp16);
                ExpandedCount = uint32_t(Tmp16.size());
                SrcData = Tmp16.data();
            } else {
                Internal::AttachmentDetail::FillExpandedArrayIndices(Mode, Count, Tmp32);
                ExpandedCount = uint32_t(Tmp32.size());
                SrcData = Tmp32.data();
            }
            if (!ExpandedCount) return;
            const VkDeviceSize Bytes = VkDeviceSize(ExpandedCount) * (UseU16 ? 2u : 4u);
            const VkIndexType IdxType = UseU16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
            Vk::SlabAlloc Slab =
                (Bytes <= (4ull << 20)) ? Vk::AllocateBufferSlab(SrcData, Bytes, Bytes, 16u) : Vk::SlabAlloc{};
            if (Slab) {
                auto& NewEntry = Internal::AttachmentDetail::ArraySpans[Key];
                NewEntry = {Slab, ExpandedCount, Bytes, IdxType, Serial};
                Mru = {Key, &NewEntry};
                Indices.Span = {Slab.Buffer, Slab.Offset, Bytes, nullptr, UINT64_MAX};
            } else {
                Indices.Span = Vk::AllocateUpload(Bytes, 16u);
                if (!Indices.Span.Data) return;
                std::memcpy(Indices.Span.Data, SrcData, size_t(Bytes));
            }
            Indices.Indexed = true;
            Indices.Count = ExpandedCount;
            Indices.Type = IdxType;
        }
    }
    IssueDrawProgram(Internal::ResolveActiveProgram(Mem), Mem, PrimType, Count, FirstVertex, Indices);
}

void Internal::ShutdownDrawEngine() {
    AttachmentDetail::ReqTpl = {};
    for (auto& [Key, Entry] : AttachmentDetail::ArraySpans) {
        ::SplatPortEngine::Renderer::Vulkan::FreeBufferSlab(Entry.Slab, Entry.LastSerial);
    }
    AttachmentDetail::ArraySpans.clear();
    AttachmentDetail::ArrayMru.fill({});
    ResetIndexedCache();
    ResetDrawSubmitCounter();
    ShutdownAliasStaging();
    ResetZeroUboCache();
    ShutdownDescriptorPools();
    ShutdownVertexBuffers();
    ShutdownStreamouts();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
