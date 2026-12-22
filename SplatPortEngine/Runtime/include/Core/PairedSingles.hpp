#pragma once

#include "Core/MemoryAccess.hpp"
#include "Core/PpcMath.hpp"
#include "CpuState.hpp"

#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace SplatPortEngine::Runtime {

extern const bool PairedInlineEnabled;

void PsMem(CPUState* Cpu, uint8_t* Mem, uint32_t Word);
void Ps(CPUState* Cpu, uint32_t Word);
void Trap(CPUState* Cpu, uint32_t Word, uint32_t Pc);

inline int PsqSignedScale(uint32_t Scale) {
    const int E = static_cast<int>(Scale & 0x3Fu);
    return E - ((E & 32) << 1);
}

inline double PsqFactor(uint32_t Scale, bool Store) {
    const int K = PsqSignedScale(Scale);
    const uint64_t Bits = static_cast<uint64_t>(1023 + (Store ? K : -K)) << 52;
    return std::bit_cast<double>(Bits);
}

inline float PsTruncateSingle(double V) {
    if (std::isnan(V) || std::isinf(V)) return float(V);
    float F = float(V);
    if (std::isinf(F) || std::fabs(double(F)) > std::fabs(V)) F = std::nextafter(F, 0.0f);
    return F;
}

inline void PsqStoreInt(uint8_t* __restrict Mem, uint32_t Ea, double V, double Factor, int32_t Lo, int32_t Hi,
                        bool Wide) {
    const uint64_t Bits = std::bit_cast<uint64_t>(V);
    int32_t Q = 0;
    if ((Bits & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull) {
        Q = (Bits >> 63) ? Lo : Hi;
    } else {
        const double Scaled = V * Factor;
        Q = Scaled < double(Lo) ? Lo : Scaled > double(Hi) ? Hi : int32_t(Scaled);
    }
    if (Wide)
        Write16(Mem, Ea, static_cast<uint16_t>(Q));
    else
        Write8(Mem, Ea, static_cast<uint8_t>(Q));
}

inline void PsqStoreFloat(uint8_t* __restrict Mem, uint32_t Ea, double V) {
    const uint64_t Bits = std::bit_cast<uint64_t>(V);
    if (((Bits >> 52) & 2047u) <= 896u) {
        Write32(Mem, Ea, static_cast<uint32_t>(Bits >> 32) & 0x80000000u);
    } else {
        WriteF32(Mem, Ea, V);
    }
}

template <bool Load, bool Single>
inline bool PsQuantTransferInline(CPUState* Cpu, uint8_t* __restrict Mem, uint32_t D, uint32_t Ea, uint32_t GqrIdx) {
    const uint32_t Gqr = Cpu->gqr[GqrIdx];
    const uint32_t Type = (Gqr >> (Load ? 16u : 0u)) & 7u;
    const uint32_t Scale = (Gqr >> (Load ? 24u : 8u)) & 0x3Fu;
    if constexpr (Load) {
        const double Factor = Type == 0u ? 1.0 : PsqFactor(Scale, false);
        switch (Type) {
        case 0:
            Cpu->f[D] = ReadF32(Mem, Ea);
            Cpu->ps1[D] = Single ? 1.0 : ReadF32(Mem, Ea + 4);
            return true;
        case 4:
            Cpu->f[D] = double(Read8(Mem, Ea)) * Factor;
            Cpu->ps1[D] = Single ? 1.0 : double(Read8(Mem, Ea + 1)) * Factor;
            return true;
        case 5:
            Cpu->f[D] = double(Read16(Mem, Ea)) * Factor;
            Cpu->ps1[D] = Single ? 1.0 : double(Read16(Mem, Ea + 2)) * Factor;
            return true;
        case 6:
            Cpu->f[D] = double(int8_t(Read8(Mem, Ea))) * Factor;
            Cpu->ps1[D] = Single ? 1.0 : double(int8_t(Read8(Mem, Ea + 1))) * Factor;
            return true;
        case 7:
            Cpu->f[D] = double(int16_t(Read16(Mem, Ea))) * Factor;
            Cpu->ps1[D] = Single ? 1.0 : double(int16_t(Read16(Mem, Ea + 2))) * Factor;
            return true;
        default: return false;
        }
    } else {
        if (Type != 0u && Type < 4u) return false;
        const double Factor = Type == 0u ? 1.0 : PsqFactor(Scale, true);
        auto StoreOne = [&](uint32_t Address, double Value) {
            switch (Type) {
            case 0: PsqStoreFloat(Mem, Address, Value); break;
            case 4: PsqStoreInt(Mem, Address, Value, Factor, 0, 255, false); break;
            case 5: PsqStoreInt(Mem, Address, Value, Factor, 0, 65535, true); break;
            case 6: PsqStoreInt(Mem, Address, Value, Factor, -128, 127, false); break;
            case 7: PsqStoreInt(Mem, Address, Value, Factor, -32768, 32767, true); break;
            default: break;
            }
        };
        StoreOne(Ea, Cpu->f[D]);
        if constexpr (!Single) StoreOne(Ea + (Type == 0u ? 4u : ((Type & 1u) ? 2u : 1u)), Cpu->ps1[D]);
        return true;
    }
}

template <uint32_t Mode, bool RecordCr> inline void PsMoveInline(CPUState* Cpu, uint32_t D, uint32_t B) {
    uint32_t P0 = std::bit_cast<uint32_t>(float(Cpu->f[B]));
    uint32_t P1 = std::bit_cast<uint32_t>(PsTruncateSingle(Cpu->ps1[B]));
    if constexpr (Mode == 1u) {
        P0 ^= 0x80000000u;
        P1 ^= 0x80000000u;
    } else if constexpr (Mode == 2u) {
        P0 &= 0x7FFFFFFFu;
        P1 &= 0x7FFFFFFFu;
    } else if constexpr (Mode == 3u) {
        P0 |= 0x80000000u;
        P1 |= 0x80000000u;
    }
    Cpu->f[D] = double(std::bit_cast<float>(P0));
    Cpu->ps1[D] = double(std::bit_cast<float>(P1));
    if constexpr (RecordCr) Cpu->cr[1] = (Cpu->fpscr >> 28) & 15u;
}

template <bool RecordCr> inline void PsMergeInline(CPUState* Cpu, uint32_t D, double First, double Second) {
    const uint32_t Exp = uint32_t(std::bit_cast<uint64_t>(Second) >> 52) & 0x7FFu;
    const float S = (Exp >= 1151u && Exp < 2047u) ? FLT_MAX : PsTruncateSingle(Second);
    Cpu->f[D] = double(float(First));
    Cpu->ps1[D] = double(S);
    if constexpr (RecordCr) Cpu->cr[1] = (Cpu->fpscr >> 28) & 15u;
}

template <uint32_t W> inline void PsConstant(CPUState* Cpu, uint8_t* __restrict Mem) {
    if (!PairedInlineEnabled) {
        PsMem(Cpu, Mem, W);
        return;
    }
    constexpr uint32_t Op = W >> 26;
    constexpr uint32_t D = (W >> 21) & 31u;
    constexpr uint32_t A = (W >> 16) & 31u;
    constexpr bool RecordCr = (W & 1u) != 0u;

    if constexpr (Op == 56 || Op == 57 || Op == 60 || Op == 61) {
        constexpr bool Load = Op < 60;
        constexpr bool Update = (Op == 57 || Op == 61);
        constexpr bool Single = ((W >> 15) & 1u) != 0u;
        constexpr int32_t Disp = static_cast<int32_t>((W & 4095u) << 20) >> 20;
        const uint32_t Ea = (Update || A ? Cpu->r[A] : 0u) + static_cast<uint32_t>(Disp);
        if (!PsQuantTransferInline<Load, Single>(Cpu, Mem, D, Ea, (W >> 12) & 7u)) {
            PsMem(Cpu, Mem, W);
            return;
        }
        if constexpr (Update) Cpu->r[A] = Ea;
        return;
    } else if constexpr (Op == 31) {
        constexpr uint32_t Spr = A | (((W >> 11) & 31u) << 5);
        constexpr uint32_t Xo = (W >> 1) & 1023u;
        constexpr uint32_t Idx =
            (Spr >= 912u && Spr <= 919u) ? (Spr - 912u) : ((Spr >= 896u && Spr <= 903u) ? (Spr - 896u) : 8u);
        if constexpr (Idx <= 7u && Xo == 467u) {
            Cpu->gqr[Idx] = Cpu->r[D];
            return;
        } else if constexpr (Idx <= 7u && Xo == 339u) {
            Cpu->r[D] = Cpu->gqr[Idx];
            return;
        }
    } else if constexpr (Op == 4) {
        constexpr uint32_t B = (W >> 11) & 31u;
        constexpr uint32_t C = (W >> 6) & 31u;
        constexpr uint32_t Xo6 = (W >> 1) & 63u;
        if constexpr (Xo6 == 6u || Xo6 == 7u || Xo6 == 38u || Xo6 == 39u) {
            constexpr bool Update = Xo6 >= 38u;
            constexpr bool Single = ((W >> 10) & 1u) != 0u;
            const uint32_t Ea = ((Update || A) ? Cpu->r[A] : 0u) + Cpu->r[B];
            if (!PsQuantTransferInline < (Xo6 & 1u) == 0u, Single > (Cpu, Mem, D, Ea, (W >> 7) & 7u)) {
                PsMem(Cpu, Mem, W);
                return;
            }
            if constexpr (Update) Cpu->r[A] = Ea;
            return;
        }

        constexpr uint32_t Xo5 = (W >> 1) & 31u;
        constexpr uint32_t Xo10 = (W >> 1) & 1023u;
        const double A0 = Cpu->f[A], A1 = Cpu->ps1[A];
        const double B0 = Cpu->f[B], B1 = Cpu->ps1[B];
        const double C0 = Cpu->f[C], C1 = Cpu->ps1[C];
        if constexpr (Xo5 == 23u) {
            Cpu->f[D] = A0 >= 0.0 ? C0 : B0;
            Cpu->ps1[D] = A1 >= 0.0 ? C1 : B1;
            if constexpr (RecordCr) Cpu->cr[1] = (Cpu->fpscr >> 28) & 15u;
            return;
        } else if constexpr (Xo5 == 10u || Xo5 == 11u || Xo5 == 12u || Xo5 == 13u || Xo5 == 14u || Xo5 == 15u ||
                             Xo5 == 18u || Xo5 == 20u || Xo5 == 21u || Xo5 == 24u || Xo5 == 25u || Xo5 == 26u ||
                             Xo5 == 28u || Xo5 == 29u || Xo5 == 30u || Xo5 == 31u) {
            double P0 = 0.0, P1 = 0.0;
            if constexpr (Xo5 == 10u) {
                P0 = A0 + B1;
                P1 = C1;
            } else if constexpr (Xo5 == 11u) {
                P0 = C0;
                P1 = A0 + B1;
            } else if constexpr (Xo5 == 12u) {
                P0 = A0 * C0;
                P1 = A1 * C0;
            } else if constexpr (Xo5 == 13u) {
                P0 = A0 * C1;
                P1 = A1 * C1;
            } else if constexpr (Xo5 == 14u) {
                P0 = std::fma(A0, C0, B0);
                P1 = std::fma(A1, C0, B1);
            } else if constexpr (Xo5 == 15u) {
                P0 = std::fma(A0, C1, B0);
                P1 = std::fma(A1, C1, B1);
            } else if constexpr (Xo5 == 18u) {
                P0 = A0 / B0;
                P1 = A1 / B1;
            } else if constexpr (Xo5 == 20u) {
                P0 = A0 - B0;
                P1 = A1 - B1;
            } else if constexpr (Xo5 == 21u) {
                P0 = A0 + B0;
                P1 = A1 + B1;
            } else if constexpr (Xo5 == 24u) {
                P0 = 1.0 / B0;
                P1 = 1.0 / B1;
            } else if constexpr (Xo5 == 25u) {
                P0 = A0 * C0;
                P1 = A1 * C1;
            } else if constexpr (Xo5 == 26u) {
                P0 = 1.0 / std::sqrt(B0);
                P1 = 1.0 / std::sqrt(B1);
            } else if constexpr (Xo5 == 28u || Xo5 == 30u) {
                P0 = std::fma(A0, C0, -B0);
                P1 = std::fma(A1, C1, -B1);
            } else {
                P0 = std::fma(A0, C0, B0);
                P1 = std::fma(A1, C1, B1);
            }
            double R0 = (Xo5 == 11u) ? double(float(P0)) : double(FlushDenormal(float(P0)));
            double R1 = (Xo5 == 10u) ? double(float(P1)) : double(FlushDenormal(float(P1)));
            if constexpr (Xo5 == 30u || Xo5 == 31u) {
                R0 = -R0;
                R1 = -R1;
            }
            Cpu->f[D] = R0;
            Cpu->ps1[D] = R1;
            if constexpr (RecordCr) Cpu->cr[1] = (Cpu->fpscr >> 28) & 15u;
            return;
        } else if constexpr (Xo10 == 0u || Xo10 == 32u || Xo10 == 64u || Xo10 == 96u) {
            constexpr uint32_t Crf = (W >> 23) & 7u;
            const uint32_t Res = (Xo10 < 64u) ? CmpF64(A0, B0) : CmpF64(A1, B1);
            Cpu->cr[Crf] = Res;
            Cpu->fpscr = (Cpu->fpscr & ~0xF000u) | (Res << 12);
            return;
        } else if constexpr (Xo10 == 72u) {
            PsMoveInline<0u, RecordCr>(Cpu, D, B);
            return;
        } else if constexpr (Xo10 == 40u) {
            PsMoveInline<1u, RecordCr>(Cpu, D, B);
            return;
        } else if constexpr (Xo10 == 264u) {
            PsMoveInline<2u, RecordCr>(Cpu, D, B);
            return;
        } else if constexpr (Xo10 == 136u) {
            PsMoveInline<3u, RecordCr>(Cpu, D, B);
            return;
        } else if constexpr (Xo10 == 528u) {
            PsMergeInline<RecordCr>(Cpu, D, A0, B0);
            return;
        } else if constexpr (Xo10 == 560u) {
            PsMergeInline<RecordCr>(Cpu, D, A0, B1);
            return;
        } else if constexpr (Xo10 == 592u) {
            PsMergeInline<RecordCr>(Cpu, D, A1, B0);
            return;
        } else if constexpr (Xo10 == 624u) {
            PsMergeInline<RecordCr>(Cpu, D, A1, B1);
            return;
        }
    }
    PsMem(Cpu, Mem, W);
}

template <uint32_t W> inline void PsConstant(CPUState* Cpu) {
    PsConstant<W>(Cpu, Cpu->mem);
}

} // namespace SplatPortEngine::Runtime
