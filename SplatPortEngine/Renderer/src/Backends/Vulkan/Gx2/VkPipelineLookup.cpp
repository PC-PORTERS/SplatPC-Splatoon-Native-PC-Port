#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Gx2/VkProgramLinkerDetail.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void ShutdownLinkerAndQueues();
void ShutdownWarmup();
void ShutdownTransferPipelines();

VkPipeline CreateGraphicsPipeline(Program& P, VkPrimitiveTopology Topology, const std::array<VkFormat, 8>& Colors,
                                  const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend, VkFormat Depth,
                                  bool Stencil, uint32_t PsUintMask, uint32_t PsSintMask, uint32_t InputCount,
                                  const void* InputAttrsVoid, bool Xfb, const PipelineSwitches& Sw);

namespace PipelineLookupDetail {

struct PipelineKeyHash {
    using is_transparent = void;

    size_t operator()(std::string_view Key) const noexcept { return size_t(Utils::HashBytes(Key.data(), Key.size())); }
};

struct PipelineReqMru {
    Program* Prog{nullptr};
    VkPrimitiveTopology Topology{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkFormat Depth{VK_FORMAT_UNDEFINED};
    bool Stencil{false};
    bool Xfb{false};
    uint32_t PsUintMask{0};
    uint32_t PsSintMask{0};
    PipelineSwitches Sw{};
    std::array<VkFormat, 8> Colors{};
    std::array<VkPipelineColorBlendAttachmentState, 8> Blend{};
    uint32_t InputCount{0};
    std::array<VertexAttrSlot, 32> InputAttrs{};
    VkPipeline Pipe{VK_NULL_HANDLE};
    uint64_t Epoch{0};
};

struct PipelineEntry {
    ::SplatPortEngine::Renderer::Vulkan::ResolvedCompileJob<VkPipeline> Job;
    std::shared_ptr<std::atomic<uint8_t>> DemandState;
};

std::unordered_map<std::string, PipelineEntry, PipelineKeyHash, std::equal_to<>> Pipelines;
std::array<std::array<PipelineReqMru, 2>, 256> Mru{};
std::array<uint8_t, 256> MruVictim{};
const PipelineReqMru* LastMruPtr{nullptr};
uint64_t LookupEpoch{1};

constexpr size_t KeyCapacity = 128u + sizeof(std::array<VkFormat, 8>) +
                               sizeof(std::array<VkPipelineColorBlendAttachmentState, 8>) +
                               32u * sizeof(VertexAttrSlot);

static size_t BuildKey(std::array<char, KeyCapacity>& Buf, const WarmPipelineSpec& Spec, bool Xfb) {
    size_t Size = 0u;
    auto Add = [&](const void* Data, size_t Bytes) {
        std::memcpy(Buf.data() + Size, Data, Bytes);
        Size += Bytes;
    };
    const uint32_t Inputs = std::min(Spec.InputCount, 32u);
    Add(&Spec.Prog->Id, sizeof(Spec.Prog->Id));
    Add(&Spec.Topology, sizeof(Spec.Topology));
    Add(&Spec.Depth, sizeof(Spec.Depth));
    Add(&Spec.Stencil, sizeof(Spec.Stencil));
    Add(&Spec.PsUintMask, sizeof(Spec.PsUintMask));
    Add(&Spec.PsSintMask, sizeof(Spec.PsSintMask));
    Add(&Xfb, sizeof(Xfb));
    Add(&Spec.Sw, sizeof(Spec.Sw));
    Add(Spec.Colors.data(), sizeof(Spec.Colors));
    Add(Spec.Blend.data(), sizeof(Spec.Blend));
    Add(&Inputs, sizeof(Inputs));
    if (Inputs > 0u) Add(Spec.InputAttrs.data(), Inputs * sizeof(VertexAttrSlot));
    return Size;
}

static PipelineEntry& FindOrPost(const WarmPipelineSpec& Spec, bool Xfb, bool Background, bool& Added) {
    std::array<char, KeyCapacity> KeyBuf{};
    const size_t KeySize = BuildKey(KeyBuf, Spec, Xfb);
    const std::string_view KeyView(KeyBuf.data(), KeySize);
    if (const auto It = Pipelines.find(KeyView); It != Pipelines.end()) {
        Added = false;
        return It->second;
    }
    (void)::SplatPortEngine::Renderer::Vulkan::GetPipelineCache();
    auto Demand = std::make_shared<std::atomic<uint8_t>>(Background ? 0u : 1u);
    if (!Background) ::SplatPortEngine::Renderer::Vulkan::AdjustPendingShaderCompileCount(1);
    PipelineEntry Entry{};
    Entry.DemandState = Demand;
    Entry.Job = ::SplatPortEngine::Renderer::Vulkan::ResolvedCompileJob<VkPipeline>(LinkerDetail::GetQueue().Post(
        [Spec, Xfb, Demand = std::move(Demand)] {
            LinkerDetail::DemandCompileGuard Guard{Demand.get()};
            return CreateGraphicsPipeline(*Spec.Prog, Spec.Topology, Spec.Colors, Spec.Blend, Spec.Depth, Spec.Stencil,
                                          Spec.PsUintMask, Spec.PsSintMask, Spec.InputCount, Spec.InputAttrs.data(),
                                          Xfb, Spec.Sw);
        },
        Background));
    Added = true;
    return Pipelines.emplace(std::string(KeyView), std::move(Entry)).first->second;
}

} // namespace PipelineLookupDetail

void EnqueueWarmPipeline(const WarmPipelineSpec& Spec) {
    if (!Spec.Prog) return;
    bool Added = false;
    (void)PipelineLookupDetail::FindOrPost(Spec, false, true, Added);
}

VkPipeline GetPipeline(Program& Prog, VkPrimitiveTopology Topology, const std::array<VkFormat, 8>& Colors,
                       const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend, VkFormat Depth, bool Stencil,
                       uint32_t PsUintMask, uint32_t PsSintMask, uint32_t InputCount, const void* InputAttrs, bool Xfb,
                       bool AllowAsync) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Pipeline);
    const auto& S = State();
    const PipelineSwitches Sw{Prog.Info[0].StreamoutMask && (S.Regs[0xA2ACu] & 1u) && (S.Regs[0xA204u] & (1u << 22)),
                              (S.Regs[0xA204u] & (1u << 19)) != 0u, (S.Regs[0xA204u] & ((1u << 26) | (1u << 27))) == 0u,
                              S.Raster.LogicOp};

    const uint32_t ClampedInputs = std::min(InputCount, 32u);
    const size_t AttrBytes = ClampedInputs * sizeof(VertexAttrSlot);
    auto MatchesMru = [&](const PipelineLookupDetail::PipelineReqMru& M) {
        if (M.Epoch != PipelineLookupDetail::LookupEpoch || M.Pipe == VK_NULL_HANDLE || M.Prog != &Prog ||
            M.Topology != Topology || M.Depth != Depth || M.Stencil != Stencil || M.Xfb != Xfb ||
            M.PsUintMask != PsUintMask || M.PsSintMask != PsSintMask || std::memcmp(&M.Sw, &Sw, sizeof(Sw)) != 0 ||
            M.InputCount != ClampedInputs || M.Colors != Colors) {
            return false;
        }
        for (unsigned I = 0u; I < 8u; ++I) {
            if (Colors[I] != VK_FORMAT_UNDEFINED &&
                std::memcmp(&M.Blend[I], &Blend[I], sizeof(VkPipelineColorBlendAttachmentState)) != 0) {
                return false;
            }
        }
        return AttrBytes == 0u || std::memcmp(M.InputAttrs.data(), InputAttrs, AttrBytes) == 0;
    };
    if (PipelineLookupDetail::LastMruPtr && MatchesMru(*PipelineLookupDetail::LastMruPtr)) {
        return PipelineLookupDetail::LastMruPtr->Pipe;
    }

    uint32_t Ph = Prog.Id * 2654435761u ^ (uint32_t(Topology) * 2246822519u) ^ (uint32_t(Colors[0]) << 5) ^
                  (uint32_t(Depth) << 11) ^ (uint32_t(Blend[0].blendEnable) << 17) ^
                  (uint32_t(Blend[0].colorWriteMask) << 19) ^ (ClampedInputs << 23) ^ (uint32_t(Sw.Discard) << 28) ^
                  (uint32_t(Xfb) << 29) ^ (uint32_t(Sw.LogicOp) << 13);
    Ph ^= Ph >> 15;
    const size_t SetIdx = Ph & (PipelineLookupDetail::Mru.size() - 1u);
    auto& Set = PipelineLookupDetail::Mru[SetIdx];
    for (size_t I = 0u; I < Set.size(); ++I) {
        if (MatchesMru(Set[I])) {
            PipelineLookupDetail::LastMruPtr = &Set[I];
            return Set[I].Pipe;
        }
    }
    const uint8_t Victim = PipelineLookupDetail::MruVictim[SetIdx];
    PipelineLookupDetail::MruVictim[SetIdx] = Victim ^ 1u;
    auto& M = Set[Victim];

    WarmPipelineSpec Spec{&Prog,      Topology,   Colors,        Blend, Depth, Stencil,
                          PsUintMask, PsSintMask, ClampedInputs, {},    Sw};
    if (AttrBytes > 0u) std::memcpy(Spec.InputAttrs.data(), InputAttrs, AttrBytes);
    bool Added = false;
    auto& Entry = PipelineLookupDetail::FindOrPost(Spec, Xfb, false, Added);
    if (Added) {
        ++Counters().Pipelines;
        if (!Xfb) WarmRecordPipeline(Spec);
    }
    if (AllowAsync && !Entry.Job.Ready()) {
        if (Entry.Job.Pending) LinkerDetail::GetQueue().Promote(Entry.Job.Pending);
        if (Entry.DemandState) LinkerDetail::MarkDemandCompile(*Entry.DemandState);
        return VK_NULL_HANDLE;
    }
    const VkPipeline Pipe = Entry.Job.Get([](const auto& J) { return LinkerDetail::GetQueue().Get(J); });
    if (Pipe) {
        M.Prog = &Prog;
        M.Topology = Topology;
        M.Depth = Depth;
        M.Stencil = Stencil;
        M.Xfb = Xfb;
        M.PsUintMask = PsUintMask;
        M.PsSintMask = PsSintMask;
        M.Sw = Sw;
        M.Colors = Colors;
        M.Blend = Blend;
        M.InputCount = ClampedInputs;
        if (AttrBytes > 0u) std::memcpy(M.InputAttrs.data(), InputAttrs, AttrBytes);
        M.Pipe = Pipe;
        M.Epoch = PipelineLookupDetail::LookupEpoch;
        PipelineLookupDetail::LastMruPtr = &M;
    }
    return Pipe;
}

void ShutdownShadersAndPipelines() {
    ShutdownWarmup();
    ShutdownLinkerAndQueues();
    ShutdownTransferPipelines();
    const VkDevice Dev = ::SplatPortEngine::Renderer::Vulkan::GetDevice();
    if (Dev) {
        for (auto& [K, Entry] : PipelineLookupDetail::Pipelines) {
            const VkPipeline Pipe = Entry.Job.Get([](const auto& J) { return J.Result.get(); });
            if (Pipe != VK_NULL_HANDLE) vkDestroyPipeline(Dev, Pipe, nullptr);
        }
    }
    PipelineLookupDetail::Pipelines.clear();
    for (auto& Set : PipelineLookupDetail::Mru) Set.fill({});
    PipelineLookupDetail::MruVictim.fill(0u);
    PipelineLookupDetail::LastMruPtr = nullptr;
    ++PipelineLookupDetail::LookupEpoch;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
