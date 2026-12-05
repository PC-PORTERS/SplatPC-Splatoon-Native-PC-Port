#pragma once

#include "Core/MemoryAccess.hpp"
#include "Core/PpcMath.hpp"
#include "CpuState.hpp"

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
    double F = 1.0;
    std::memcpy(&F, &Bits, sizeof(F));
    return F;
}

inline void PsqStoreInt(uint8_t* __restrict Mem, uint32_t Ea, double V, double Factor, int32_t Lo, int32_t Hi,
                        bool Wide) {
    uint64_t Bits = 0;
    std::memcpy(&Bits, &V, sizeof(Bits));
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
    uint64_t Bits = 0;
    std::memcpy(&Bits, &V, sizeof(Bits));
    if (((Bits >> 52) & 2047u) <= 896u) {
        Write32(Mem, Ea, static_cast<uint32_t>(Bits >> 32) & 0x80000000u);
    } else {
        WriteF32(Mem, Ea, V);
    }
}

template <uint32_t W> inline void PsConstant(CPUState* Cpu, uint8_t* __restrict Mem) {
    if (!PairedInlineEnabled) {
        PsMem(Cpu, Mem, W);
        return;
    }
    constexpr uint32_t Op = W >> 26;
    constexpr uint32_t D = (W >> 21) & 31u;
    constexpr uint32_t A = (W >> 16) & 31u;

    if constexpr (Op == 56 || Op == 57 || Op == 60 || Op == 61) {
        constexpr bool Load = Op < 60;
        constexpr bool Update = (Op == 57 || Op == 61);
        constexpr bool Single = (W >> 15) & 1u;
        const uint32_t Gqr = Cpu->gqr[(W >> 12) & 7u];
        const uint32_t Type = (Gqr >> (Load ? 16u : 0u)) & 7u;
        const uint32_t Scale = (Gqr >> (Load ? 24u : 8u)) & 0x3Fu;
        constexpr int32_t Disp = static_cast<int32_t>((W & 4095u) << 20) >> 20;
        const uint32_t Ea = (Update || A ? Cpu->r[A] : 0u) + static_cast<uint32_t>(Disp);

        if constexpr (Load) {
            const double Factor = Type == 0u ? 1.0 : PsqFactor(Scale, false);
            switch (Type) {
            case 0:
                Cpu->f[D] = ReadF32(Mem, Ea);
                Cpu->ps1[D] = Single ? 1.0 : ReadF32(Mem, Ea + 4);
                break;
            case 4:
                Cpu->f[D] = double(Read8(Mem, Ea)) * Factor;
                Cpu->ps1[D] = Single ? 1.0 : double(Read8(Mem, Ea + 1)) * Factor;
                break;
            case 5:
                Cpu->f[D] = double(Read16(Mem, Ea)) * Factor;
                Cpu->ps1[D] = Single ? 1.0 : double(Read16(Mem, Ea + 2)) * Factor;
                break;
            case 6:
                Cpu->f[D] = double(int8_t(Read8(Mem, Ea))) * Factor;
                Cpu->ps1[D] = Single ? 1.0 : double(int8_t(Read8(Mem, Ea + 1))) * Factor;
                break;
            case 7:
                Cpu->f[D] = double(int16_t(Read16(Mem, Ea))) * Factor;
                Cpu->ps1[D] = Single ? 1.0 : double(int16_t(Read16(Mem, Ea + 2))) * Factor;
                break;
            default: PsMem(Cpu, Mem, W); return;
            }
        } else {
            if (Type != 0 && Type < 4) {
                PsMem(Cpu, Mem, W);
                return;
            }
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
            if constexpr (!Single) StoreOne(Ea + (Type == 0 ? 4u : ((Type & 1u) ? 2u : 1u)), Cpu->ps1[D]);
        }
        if constexpr (Update) Cpu->r[A] = Ea;
        return;
    } else if constexpr (Op == 4) {
        constexpr uint32_t B = (W >> 11) & 31u;
        constexpr uint32_t C = (W >> 6) & 31u;
        constexpr uint32_t Xo = (W >> 1) & 31u;
        const double A0 = Cpu->f[A], A1 = Cpu->ps1[A];
        const double B0 = Cpu->f[B], B1 = Cpu->ps1[B];
        const double C0 = Cpu->f[C], C1 = Cpu->ps1[C];
        double P0 = 0.0, P1 = 0.0;
        if constexpr (Xo == 10) {
            P0 = A0 + B1;
            P1 = C1;
        } else if constexpr (Xo == 11) {
            P0 = C0;
            P1 = A0 + B1;
        } else if constexpr (Xo == 12) {
            P0 = A0 * C0;
            P1 = A1 * C0;
        } else if constexpr (Xo == 13) {
            P0 = A0 * C1;
            P1 = A1 * C1;
        } else if constexpr (Xo == 14) {
            P0 = std::fma(A0, C0, B0);
            P1 = std::fma(A1, C0, B1);
        } else if constexpr (Xo == 15) {
            P0 = std::fma(A0, C1, B0);
            P1 = std::fma(A1, C1, B1);
        } else if constexpr (Xo == 20) {
            P0 = A0 - B0;
            P1 = A1 - B1;
        } else if constexpr (Xo == 21) {
            P0 = A0 + B0;
            P1 = A1 + B1;
        } else if constexpr (Xo == 25) {
            P0 = A0 * C0;
            P1 = A1 * C1;
        } else if constexpr (Xo == 28) {
            P0 = std::fma(A0, C0, -B0);
            P1 = std::fma(A1, C1, -B1);
        } else if constexpr (Xo == 29) {
            P0 = std::fma(A0, C0, B0);
            P1 = std::fma(A1, C1, B1);
        } else {
            PsMem(Cpu, Mem, W);
            return;
        }

        Cpu->f[D] = (Xo == 11) ? double(float(P0)) : double(FlushDenormal(float(P0)));
        Cpu->ps1[D] = (Xo == 10) ? double(float(P1)) : double(FlushDenormal(float(P1)));
        if constexpr ((W & 1u) != 0) Cpu->cr[1] = (Cpu->fpscr >> 28) & 15u;
        return;
    }
    PsMem(Cpu, Mem, W);
}

template <uint32_t W> inline void PsConstant(CPUState* Cpu) {
    PsConstant<W>(Cpu, Cpu->mem);
}

} // namespace SplatPortEngine::Runtime
