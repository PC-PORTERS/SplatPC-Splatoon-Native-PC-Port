#include "Backends/Vulkan/VkGpuProfile.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkInternal.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {
namespace GpuProfDetail {

constexpr uint32_t QueryCapacity = 512u;

enum class ZoneKind : uint8_t { Submit = 0, Pass = 1 };

struct PendingZone {
    uint64_t Serial{0};
    uint64_t FrameEpoch{0};
    ZoneKind Kind{ZoneKind::Submit};
    uint16_t StartQuery{0};
    uint16_t EndQuery{0};
    uint32_t FboId{0};
    uint16_t Width{0};
    uint16_t Height{0};
    bool DepthOnly{false};
    uint32_t Draws{0};
};

struct FrameAccum {
    uint64_t Epoch{0};
    uint64_t TotalGpuNs{0};
    uint64_t PassGpuNs{0};
    uint32_t PassCount{0};
    std::vector<GpuPassSample> Passes;
};

struct ProfileState {
    VkQueryPool Pool{VK_NULL_HANDLE};
    bool InitTried{false};
    uint32_t NextSlot{0};
    std::array<bool, QueryCapacity / 2u> SlotBusy{};
    std::deque<PendingZone> Pending;
    bool SubmitOpen{false};
    PendingZone ActiveSubmit{};
    bool PassOpen{false};
    PendingZone ActivePass{};
    FrameAccum Accum{};
    GpuFrameSnapshot Snapshot{};
};

static ProfileState& State() {
    static ProfileState S;
    return S;
}

static bool EnsurePool() {
    auto& P = State();
    if (P.Pool != VK_NULL_HANDLE) return true;
    if (P.InitTried || !IsDeviceReady()) return false;
    P.InitTried = true;
    const auto& Caps = GetCaps();
    if (Caps.Limits.timestampPeriod <= 0.0f || Caps.TimestampValidBits == 0u) return false;
    P.Snapshot.Supported = true;

    VkQueryPoolCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    Info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    Info.queryCount = QueryCapacity;
    if (vkCreateQueryPool(GetDevice(), &Info, nullptr, &P.Pool) != VK_SUCCESS) {
        P.Pool = VK_NULL_HANDLE;
        return false;
    }
    vkResetQueryPool(GetDevice(), P.Pool, 0u, QueryCapacity);
    return true;
}

static int AllocSlotPair() {
    auto& P = State();
    constexpr uint32_t PairCount = QueryCapacity / 2u;
    for (uint32_t Probe = 0u; Probe < PairCount; ++Probe) {
        const uint32_t Idx = (P.NextSlot + Probe) % PairCount;
        if (P.SlotBusy[Idx]) continue;
        P.SlotBusy[Idx] = true;
        P.NextSlot = (Idx + 1u) % PairCount;
        return int(Idx);
    }
    return -1;
}

static uint64_t TicksToNs(uint64_t T0, uint64_t T1, uint32_t ValidBits, double Period) {
    const uint64_t Mask = ValidBits >= 64u ? ~0ull : ((1ull << ValidBits) - 1ull);
    const uint64_t Delta = (T1 - T0) & Mask;
    return static_cast<uint64_t>(double(Delta) * Period);
}

static void PublishAccumLocked(ProfileState& P) {
    auto& A = P.Accum;
    if (!A.Epoch) return;
    P.Snapshot.TotalGpuNs = A.TotalGpuNs;
    P.Snapshot.PassGpuNs = A.PassGpuNs;
    P.Snapshot.PassCount = A.PassCount;
    std::sort(A.Passes.begin(), A.Passes.end(),
              [](const GpuPassSample& X, const GpuPassSample& Y) { return X.GpuNs > Y.GpuNs; });
    for (size_t I = 0; I < P.Snapshot.TopPasses.size(); ++I) {
        P.Snapshot.TopPasses[I] = (I < A.Passes.size()) ? A.Passes[I] : GpuPassSample{};
    }
    A = {};
}

static void RecordCompletedZone(ProfileState& P, const PendingZone& Z, uint64_t Ns) {
    auto& A = P.Accum;
    if (A.Epoch != Z.FrameEpoch) {
        PublishAccumLocked(P);
        A.Epoch = Z.FrameEpoch;
    }
    if (Z.Kind == ZoneKind::Submit) {
        A.TotalGpuNs += Ns;
        return;
    }
    A.PassGpuNs += Ns;
    ++A.PassCount;
    for (auto& Existing : A.Passes) {
        if (Existing.FboId == Z.FboId && Existing.Width == Z.Width && Existing.Height == Z.Height &&
            Existing.DepthOnly == Z.DepthOnly) {
            Existing.Draws += Z.Draws;
            Existing.GpuNs += Ns;
            return;
        }
    }
    A.Passes.push_back({Z.FboId, Z.Width, Z.Height, Z.DepthOnly, Z.Draws, Ns});
}

} // namespace GpuProfDetail

namespace Detail {

void NoteGpuSubmitBegin(VkCommandBuffer Cb) {
    if (!Gx2::IsRenderBusyEnabled() || Cb == VK_NULL_HANDLE || !GpuProfDetail::EnsurePool()) return;
    auto& P = GpuProfDetail::State();
    const int Pair = GpuProfDetail::AllocSlotPair();
    if (Pair < 0) return;
    P.ActiveSubmit = {0u, Gx2::FrameEpoch.load(std::memory_order_relaxed), GpuProfDetail::ZoneKind::Submit,
                      static_cast<uint16_t>(Pair * 2), static_cast<uint16_t>(Pair * 2 + 1)};
    P.SubmitOpen = true;
    vkCmdWriteTimestamp2(Cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, P.Pool, P.ActiveSubmit.StartQuery);
}

void NoteGpuSubmitEnd(VkCommandBuffer Cb, uint64_t Serial) {
    auto& P = GpuProfDetail::State();
    if (P.PassOpen) EndGpuPass(Cb);
    if (P.SubmitOpen) {
        P.SubmitOpen = false;
        if (Cb != VK_NULL_HANDLE && P.Pool != VK_NULL_HANDLE) {
            vkCmdWriteTimestamp2(Cb, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, P.Pool, P.ActiveSubmit.EndQuery);
            P.ActiveSubmit.Serial = Serial;
            P.Pending.push_back(P.ActiveSubmit);
        } else {
            P.SlotBusy[P.ActiveSubmit.StartQuery / 2u] = false;
        }
    }
    for (auto& Z : P.Pending) {
        if (Z.Serial == 0u) Z.Serial = Serial;
    }
}

void HarvestGpuProfile(uint64_t CompletedSerial) {
    auto& P = GpuProfDetail::State();
    if (P.Pool == VK_NULL_HANDLE || P.Pending.empty()) return;
    const auto& Caps = GetCaps();
    const double Period = double(Caps.Limits.timestampPeriod);
    const uint32_t Bits = Caps.TimestampValidBits;
    const uint64_t CurEpoch = Gx2::FrameEpoch.load(std::memory_order_relaxed);

    while (!P.Pending.empty()) {
        const auto& Z = P.Pending.front();
        if (Z.Serial == 0u || Z.Serial > CompletedSerial) break;
        uint64_t Ticks[2]{};
        const VkResult Res = vkGetQueryPoolResults(GetDevice(), P.Pool, Z.StartQuery, 2u, sizeof(Ticks), Ticks,
                                                   sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
        if (Res == VK_NOT_READY) break;
        if (Res == VK_SUCCESS)
            GpuProfDetail::RecordCompletedZone(P, Z, GpuProfDetail::TicksToNs(Ticks[0], Ticks[1], Bits, Period));
        vkResetQueryPool(GetDevice(), P.Pool, Z.StartQuery, 2u);
        P.SlotBusy[Z.StartQuery / 2u] = false;
        P.Pending.pop_front();
    }
    if (P.Accum.Epoch != 0u && P.Accum.Epoch + 1u < CurEpoch && P.Pending.empty()) {
        GpuProfDetail::PublishAccumLocked(P);
    }
}

void ShutdownGpuProfile(VkDevice Device) {
    auto& P = GpuProfDetail::State();
    if (P.Pool != VK_NULL_HANDLE && Device != VK_NULL_HANDLE) vkDestroyQueryPool(Device, P.Pool, nullptr);
    P = {};
}

} // namespace Detail

void BeginGpuPass(VkCommandBuffer Cb, uint32_t FboId, uint16_t Width, uint16_t Height, bool DepthOnly) {
    if (!Gx2::IsRenderBusyEnabled() || Cb == VK_NULL_HANDLE || !GpuProfDetail::EnsurePool()) return;
    auto& P = GpuProfDetail::State();
    if (P.PassOpen) return;
    const int Pair = GpuProfDetail::AllocSlotPair();
    if (Pair < 0) return;
    P.ActivePass = {0u,
                    Gx2::FrameEpoch.load(std::memory_order_relaxed),
                    GpuProfDetail::ZoneKind::Pass,
                    static_cast<uint16_t>(Pair * 2),
                    static_cast<uint16_t>(Pair * 2 + 1),
                    FboId,
                    Width,
                    Height,
                    DepthOnly,
                    0u};
    P.PassOpen = true;
    vkCmdWriteTimestamp2(Cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, P.Pool, P.ActivePass.StartQuery);
}

void CountGpuPassDraw() {
    auto& P = GpuProfDetail::State();
    if (P.PassOpen) ++P.ActivePass.Draws;
}

void EndGpuPass(VkCommandBuffer Cb) {
    auto& P = GpuProfDetail::State();
    if (!P.PassOpen) return;
    P.PassOpen = false;
    if (Cb != VK_NULL_HANDLE && P.Pool != VK_NULL_HANDLE) {
        vkCmdWriteTimestamp2(Cb, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, P.Pool, P.ActivePass.EndQuery);
        P.Pending.push_back(P.ActivePass);
    } else {
        P.SlotBusy[P.ActivePass.StartQuery / 2u] = false;
    }
}

GpuFrameSnapshot GetLastGpuFrameSnapshot() {
    return GpuProfDetail::State().Snapshot;
}

} // namespace SplatPortEngine::Renderer::Vulkan
