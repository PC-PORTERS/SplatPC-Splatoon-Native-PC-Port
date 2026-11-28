#include "Gx2/FetchDecode.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

static uint32_t ReadLe32(const uint8_t* Ptr) {
    return uint32_t(Ptr[0]) | (uint32_t(Ptr[1]) << 8) | (uint32_t(Ptr[2]) << 16) | (uint32_t(Ptr[3]) << 24);
}

inline constexpr uint32_t Gx2ToHwFormat[20] = {1u,    2u,    5u,    6u,    7u,    0xDu,  0xEu,  0xFu,  0x10u, 0x16u,
                                               0x1Au, 0x19u, 0x1Du, 0x1Eu, 0x1Fu, 0x20u, 0x2Fu, 0x30u, 0x22u, 0x23u};

static bool Gx2TypeFromHw(uint32_t HwFormat, uint32_t& OutType) {
    for (uint32_t Index = 0u; Index < 20u; ++Index) {
        if (Gx2ToHwFormat[Index] == HwFormat) {
            OutType = Index;
            return true;
        }
    }
    return false;
}

} // namespace Detail

bool DecodeFetchProgram(const uint8_t* Program, uint32_t Size, std::vector<R700FetchAttribute>& OutAttributes,
                        const uint32_t* Divisors) {
    OutAttributes.clear();
    if (!Program || Size < 16u || (Size & 7u) != 0u) return false;

    for (uint32_t Cf = 0u; Cf + 8u <= Size; Cf += 8u) {
        const uint32_t W0 = Detail::ReadLe32(Program + Cf);
        const uint32_t W1 = Detail::ReadLe32(Program + Cf + 4u);
        const uint32_t Inst = (W1 >> 23) & 0x7Fu;
        if (Inst == 2u || Inst == 3u) {
            const uint32_t Count = ((W1 >> 10) & 7u) + (((W1 >> 19) & 1u) << 3) + 1u;
            const uint64_t Clause = uint64_t(W0) * 8u;
            if (Clause + uint64_t(Count) * 16u > Size) return false;
            for (uint32_t I = 0u; I < Count; ++I) {
                const uint8_t* V = Program + Clause + I * 16u;
                const uint32_t V0 = Detail::ReadLe32(V);
                const uint32_t V1 = Detail::ReadLe32(V + 4u);
                const uint32_t V2 = Detail::ReadLe32(V + 8u);
                if ((V0 & 0x1Fu) != 1u) continue;
                const uint32_t BufferId = (V0 >> 8) & 0xFFu;
                if (BufferId < 0xA0u || BufferId >= 0xB0u) return false;
                uint32_t Type = 0u;
                if (!Detail::Gx2TypeFromHw((V1 >> 22) & 0x3Fu, Type)) return false;

                const uint32_t Nfa = (V1 >> 28) & 3u;
                R700FetchAttribute Attr{};
                Attr.Semantic = V1 & 0xFFu;
                Attr.Buffer = BufferId - 0xA0u;
                Attr.Offset = V2 & 0xFFFFu;
                Attr.Format = Type |
                              (Nfa == 1u   ? 0x100u
                               : Nfa == 2u ? 0x800u
                                           : 0u) |
                              (((V1 >> 30) & 1u) != 0u ? 0x200u : 0u);
                Attr.Endian = (V2 >> 16) & 3u;
                Attr.PerInstance = ((V0 >> 5) & 3u) == 1u;
                if (Attr.PerInstance) {
                    const uint32_t Select = (V0 >> 24) & 3u;
                    Attr.Divisor = (Select == 1u || Select == 2u) ? (Divisors ? Divisors[Select - 1u] : 0u) : 1u;
                    if (Attr.Divisor == 0u) Attr.Divisor = 1u;
                }
                for (uint32_t C = 0u; C < 4u; ++C) {
                    Attr.DestinationSelect |= ((V1 >> (9u + 3u * C)) & 7u) << (24u - 8u * C);
                }
                OutAttributes.push_back(Attr);
            }
        }
        if (((W1 >> 21) & 1u) != 0u) break;
        if (Inst == 0x14u || Inst == 0x13u) break;
    }
    return !OutAttributes.empty();
}

} // namespace SplatPortEngine::Renderer::Gx2
