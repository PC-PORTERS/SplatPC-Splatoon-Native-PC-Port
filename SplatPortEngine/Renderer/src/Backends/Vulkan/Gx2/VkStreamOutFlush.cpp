#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStreamOutRing.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

bool HasPendingStreamouts() {
    return StreamOutDetail::RingState().ActiveCount != 0u;
}

static void FlushStreamoutsImpl(uint8_t* Mem, bool OnlyCompleted) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    auto& R = StreamOutDetail::RingState();
    if (R.ActiveCount == 0u) return;
    if (!Mem) Mem = R.LastMem;
    if (!Mem) return;

    const bool DirectMapped = (R.XfbRing.Memory.Mapped != nullptr);
    if (OnlyCompleted && !DirectMapped) return;
    const uint64_t DoneSerial = Vk::GetCompletedSerial();
    bool HasInFlight = false;
    bool HasReady = false;
    for (const auto& E : R.Entries) {
        if (!E.Active) continue;
        if (E.SubmitSerial <= DoneSerial)
            HasReady = true;
        else
            HasInFlight = true;
    }
    if (OnlyCompleted && !HasReady) return;

    std::array<std::array<VkDeviceSize, 4>, StreamOutDetail::MaxBatch> ScratchOffsets{};
    const VkDeviceSize ScratchTotal = DirectMapped ? 0u : StreamOutDetail::PrepareReadbackScratch(ScratchOffsets);
    if (!OnlyCompleted && (HasInFlight || (!DirectMapped && ScratchTotal > 0u)) && !Vk::FinishCommands()) return;
    auto& S = State();
    if (DirectMapped) Vk::InvalidateMappedMemory(R.XfbRing.Memory);
    if (!DirectMapped && ScratchTotal > 0u) Vk::InvalidateMappedMemory(R.ReadbackScratch.Memory);
    Vk::InvalidateMappedMemory(R.CounterRing.Memory);

    for (size_t Idx = 0u; Idx < StreamOutDetail::MaxBatch; ++Idx) {
        auto& E = R.Entries[Idx];
        if (!E.Active || (OnlyCompleted && E.SubmitSerial > DoneSerial)) continue;
        for (unsigned I = 0u; I < E.Count; ++I) {
            if (!(E.Mask & (1u << I))) continue;
            uint32_t Written = 0u;
            const VkDeviceSize CtrOff = (Idx * 4u + I) * StreamOutDetail::CounterStride;
            std::memcpy(&Written, R.CounterRing.Memory.Mapped + CtrOff, 4u);
            const VkDeviceSize Cap = E.Oversize[I].Handle ? E.Oversize[I].Size : E.RingBytes[I];
            if (Written < E.Offsets[I] || Written > Cap) continue;
            const uint8_t* Mapped = nullptr;
            if (E.Oversize[I].Handle) {
                if (!Vk::InvalidateMappedMemory(E.Oversize[I].Memory)) continue;
                Mapped = E.Oversize[I].Memory.Mapped;
            } else if (DirectMapped) {
                Mapped = R.XfbRing.Memory.Mapped + E.RingOffset[I];
            } else if (R.ReadbackScratch.Memory.Mapped) {
                Mapped = R.ReadbackScratch.Memory.Mapped + ScratchOffsets[Idx][I];
            }
            if (!Mapped) continue;
            const uint32_t End = std::min(Written, E.Sizes[I]);
            const bool CpuIntact =
                !MemoryAccessible(Mem, E.Addresses[I], E.Sizes[I]) ||
                ::SplatPortEngine::Utils::HashBytes(Mem + E.Addresses[I], E.Sizes[I]) == E.MemHashes[I];
            if (CpuIntact) {
                WritebackStreamoutEntry(Mem, E.Addresses[I], E.Offsets[I], End, E.Info->StreamoutStrides[I],
                                        E.Info->StreamoutWrittenWords[I], Mapped);
                if (End > E.Offsets[I]) {
                    ::SplatPortEngine::Renderer::Gx2::NotifyGuestRegionWrite(E.Addresses[I] + E.Offsets[I],
                                                                             End - E.Offsets[I]);
                    Invalidate(0xC7u, E.Addresses[I] + E.Offsets[I], End - E.Offsets[I]);
                }
            } else {
                InvalidateGpuStreamoutRange(E.Addresses[I], E.Sizes[I]);
            }
            if (S.Regs[0xA2B7u + I * 4u] == E.Expected[I]) S.Regs[0xA2B7u + I * 4u] = Written;
        }
        StreamOutDetail::RetireEntry(E);
    }
}

void FlushStreamouts(uint8_t* Mem) {
    FlushStreamoutsImpl(Mem, false);
}

void FlushCompletedStreamouts(uint8_t* Mem) {
    FlushStreamoutsImpl(Mem, true);
}

bool OverlapsPendingStreamout(uint32_t Address, uint64_t Size) {
    const auto& R = StreamOutDetail::RingState();
    if (!Address || !Size || R.ActiveMask == 0u) return false;
    const uint64_t End = uint64_t(Address) + Size;
    if (End <= R.MinAddr || Address >= R.MaxEnd) return false;
    for (uint64_t M = R.ActiveMask; M != 0u; M &= M - 1u) {
        const auto& E = R.Entries[static_cast<size_t>(std::countr_zero(M))];
        for (unsigned I = 0u; I < E.Count; ++I) {
            if ((E.Mask & (1u << I)) && E.Sizes[I] && uint64_t(E.Addresses[I]) < End &&
                uint64_t(E.Addresses[I]) + E.Sizes[I] > Address) {
                return true;
            }
        }
    }
    return false;
}

void FlushStreamoutsIfOverlaps(uint8_t* Mem, uint32_t Address, uint64_t Size) {
    if (OverlapsPendingStreamout(Address, Size)) FlushStreamouts(Mem);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
