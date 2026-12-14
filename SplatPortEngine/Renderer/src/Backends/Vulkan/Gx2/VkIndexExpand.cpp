#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Utils/Binary.hpp"

#include <immintrin.h>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

static uint32_t ReadGuestIndex(const uint8_t* Ptr, bool IsU32, bool NeedSwap) {
    if (IsU32) return NeedSwap ? Utils::ReadBe32(Ptr) : Utils::ReadLe32(Ptr);
    return NeedSwap ? Utils::ReadBe16(Ptr) : Utils::ReadLe16(Ptr);
}

bool ExpandPrimitiveIndices(const uint8_t* Src, uint32_t Count, bool IsU32, bool NeedSwap, unsigned Mode,
                            VkPrimitiveTopology Topology, bool RestartOn, uint32_t Restart, std::vector<uint32_t>& Out,
                            bool& OutVkRestart) {
    Out.clear();
    Out.reserve(Count + 8u);
    const size_t Step = IsU32 ? 4u : 2u;
    if (Mode == 0x13u || Mode == 0x14u) {
        const bool Strip = (Mode == 0x14u);
        std::vector<uint32_t> Segment;
        auto Emit = [&] {
            for (size_t I = 0u; I + 3u < Segment.size(); I += (Strip ? 2u : 4u)) {
                const uint32_t A = Segment[I], B = Segment[I + 1u], C = Segment[I + 2u], D = Segment[I + 3u];
                if (Strip)
                    Out.insert(Out.end(), {A, B, D, C});
                else
                    Out.insert(Out.end(), {A, B, C, D});
            }
            Segment.clear();
        };
        for (uint32_t I = 0u; I < Count; ++I) {
            const uint32_t V = ReadGuestIndex(Src + I * Step, IsU32, NeedSwap);
            if (RestartOn && V == Restart)
                Emit();
            else
                Segment.push_back(V);
        }
        Emit();
        OutVkRestart = false;
    } else {
        const bool VkRestart =
            RestartOn && (!IsListTopology(Topology) || ::SplatPortEngine::Renderer::Vulkan::GetCaps().ListRestart);
        uint32_t First = UINT32_MAX;
        bool SegmentOpen = false;
        for (uint32_t I = 0u; I < Count; ++I) {
            const uint32_t V = ReadGuestIndex(Src + I * Step, IsU32, NeedSwap);
            if (RestartOn && V == Restart) {
                if (Mode == 0x0Du && SegmentOpen && First != UINT32_MAX) Out.push_back(First);
                SegmentOpen = false;
                First = UINT32_MAX;
                if (VkRestart) Out.push_back(0xFFFFFFFFu);
                continue;
            }
            if (!SegmentOpen) {
                First = V;
                SegmentOpen = true;
            }
            Out.push_back(V);
        }
        if (Mode == 0x0Du && SegmentOpen && First != UINT32_MAX) Out.push_back(First);
        OutVkRestart = VkRestart;
    }
    return !Out.empty();
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((target("ssse3")))
#endif
void CopySwappedIndices(uint8_t* Dst, const uint8_t* Src, uint32_t Count, bool IsU32) {
    const size_t Bytes = size_t(Count) * (IsU32 ? 4u : 2u);
    size_t I = 0;
#if defined(__x86_64__)
    if (__builtin_cpu_supports("ssse3") != 0) {
        const __m128i Order = IsU32 ? _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12)
                                    : _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
        for (; I + 16u <= Bytes; I += 16u) {
            _mm_storeu_si128(reinterpret_cast<__m128i*>(Dst + I),
                             _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(Src + I)), Order));
        }
    }
#endif
    for (; I < Bytes; I += (IsU32 ? 4u : 2u)) {
        if (IsU32) {
            Utils::WriteLe32(Dst + I, Utils::ReadBe32(Src + I));
        } else {
            Utils::WriteLe16(Dst + I, Utils::ReadBe16(Src + I));
        }
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
