#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkDevice.hpp"

#include <array>
#include <cstring>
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

struct VertexAttrSlot {
    uint32_t Location{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    uint32_t Stride{0};
    uint32_t Rate{0};
    uint32_t Divisor{1};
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

std::unordered_map<std::string, VkPipeline, PipelineKeyHash, std::equal_to<>> Pipelines;
std::array<PipelineReqMru, 64> Mru{};
uint64_t LookupEpoch{1};

} // namespace PipelineLookupDetail

VkPipeline GetPipeline(Program& Prog, VkPrimitiveTopology Topology, const std::array<VkFormat, 8>& Colors,
                       const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend, VkFormat Depth, bool Stencil,
                       uint32_t PsUintMask, uint32_t PsSintMask, uint32_t InputCount, const void* InputAttrs,
                       bool Xfb) {
    const auto& S = State();
    const PipelineSwitches Sw{Prog.Info[0].StreamoutMask && (S.Regs[0xA2ACu] & 1u) && (S.Regs[0xA204u] & (1u << 22)),
                              (S.Regs[0xA204u] & (1u << 19)) != 0u, (S.Regs[0xA204u] & (1u << 27)) == 0u};

    const uint32_t ClampedInputs = std::min(InputCount, 32u);
    uint32_t Ph = Prog.Id * 2654435761u ^ (uint32_t(Topology) * 2246822519u) ^ (uint32_t(Colors[0]) << 5) ^
                  (uint32_t(Depth) << 11) ^ (uint32_t(Blend[0].blendEnable) << 17) ^
                  (uint32_t(Blend[0].colorWriteMask) << 19) ^ (ClampedInputs << 23) ^ (uint32_t(Sw.Discard) << 28) ^
                  (uint32_t(Xfb) << 29);
    Ph ^= Ph >> 15;
    auto& M = PipelineLookupDetail::Mru[Ph & (PipelineLookupDetail::Mru.size() - 1u)];
    const size_t AttrBytes = ClampedInputs * sizeof(PipelineLookupDetail::VertexAttrSlot);
    if (M.Epoch == PipelineLookupDetail::LookupEpoch && M.Pipe != VK_NULL_HANDLE && M.Prog == &Prog &&
        M.Topology == Topology && M.Depth == Depth && M.Stencil == Stencil && M.Xfb == Xfb &&
        M.PsUintMask == PsUintMask && M.PsSintMask == PsSintMask && M.Sw.Discard == Sw.Discard &&
        M.Sw.HalfZ == Sw.HalfZ && M.Sw.ZClip == Sw.ZClip && M.InputCount == ClampedInputs && M.Colors == Colors &&
        std::memcmp(M.Blend.data(), Blend.data(), sizeof(Blend)) == 0 &&
        (AttrBytes == 0u || std::memcmp(M.InputAttrs.data(), InputAttrs, AttrBytes) == 0)) {
        return M.Pipe;
    }

    constexpr size_t KeyCap =
        128u + sizeof(Colors) + sizeof(Blend) + 32u * sizeof(PipelineLookupDetail::VertexAttrSlot);
    std::array<char, KeyCap> KeyBuf{};
    size_t KeySize = 0u;
    auto Add = [&](const void* Data, size_t Bytes) {
        std::memcpy(KeyBuf.data() + KeySize, Data, Bytes);
        KeySize += Bytes;
    };
    Add(&Prog.Id, sizeof(Prog.Id));
    Add(&Topology, sizeof(Topology));
    Add(&Depth, sizeof(Depth));
    Add(&Stencil, sizeof(Stencil));
    Add(&PsUintMask, sizeof(PsUintMask));
    Add(&PsSintMask, sizeof(PsSintMask));
    Add(&Xfb, sizeof(Xfb));
    Add(&Sw, sizeof(Sw));
    Add(Colors.data(), sizeof(Colors));
    Add(Blend.data(), sizeof(Blend));
    Add(&ClampedInputs, sizeof(ClampedInputs));
    if (AttrBytes > 0u) Add(InputAttrs, AttrBytes);

    const std::string_view KeyView(KeyBuf.data(), KeySize);
    VkPipeline Pipe = VK_NULL_HANDLE;
    if (const auto It = PipelineLookupDetail::Pipelines.find(KeyView); It != PipelineLookupDetail::Pipelines.end()) {
        Pipe = It->second;
    } else {
        Pipe = CreateGraphicsPipeline(Prog, Topology, Colors, Blend, Depth, Stencil, PsUintMask, PsSintMask,
                                      ClampedInputs, InputAttrs, Xfb, Sw);
        if (Pipe) {
            PipelineLookupDetail::Pipelines.emplace(std::string(KeyView), Pipe);
            ++Counters().Pipelines;
        }
    }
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
    }
    return Pipe;
}

void ShutdownShadersAndPipelines() {
    ShutdownWarmup();
    ShutdownLinkerAndQueues();
    ShutdownTransferPipelines();
    const VkDevice Dev = ::SplatPortEngine::Renderer::Vulkan::GetDevice();
    if (Dev) {
        for (auto& [K, P] : PipelineLookupDetail::Pipelines) vkDestroyPipeline(Dev, P, nullptr);
    }
    PipelineLookupDetail::Pipelines.clear();
    PipelineLookupDetail::Mru.fill({});
    ++PipelineLookupDetail::LookupEpoch;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
