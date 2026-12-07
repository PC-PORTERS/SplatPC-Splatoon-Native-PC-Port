#pragma once

#include "CpuState.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace SplatPortEngine::Runtime {

inline uint32_t DivW(uint32_t A, uint32_t B) {
    if (B == 0) return static_cast<int32_t>(A) < 0 ? 0xFFFFFFFFu : 0u;
    if (A == 0x80000000u && B == 0xFFFFFFFFu) return 0xFFFFFFFFu;
    return static_cast<uint32_t>(static_cast<int32_t>(A) / static_cast<int32_t>(B));
}

inline uint32_t DivWu(uint32_t A, uint32_t B) {
    return B ? A / B : 0u;
}
inline uint32_t Abs32(uint32_t V) {
    return static_cast<uint32_t>(std::abs(static_cast<int32_t>(V)));
}

inline uint32_t Rotl32(uint32_t V, uint32_t N) {
    N &= 31u;
    return (V << N) | (V >> ((32u - N) & 31u));
}

inline uint32_t Rotr32(uint32_t V, uint32_t N) {
    N &= 31u;
    return (V >> N) | (V << ((32u - N) & 31u));
}

inline uint32_t Clz32(uint32_t V) {
    if (V == 0) return 32u;
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<uint32_t>(__builtin_clz(V));
#elif defined(_MSC_VER)
    unsigned long Index = 0;
    _BitScanReverse(&Index, V);
    return 31u - static_cast<uint32_t>(Index);
#else
    uint32_t N = 0;
    while (!(V & 0x80000000u)) {
        ++N;
        V <<= 1;
    }
    return N;
#endif
}

inline uint32_t Clo32(uint32_t V) {
    return Clz32(~V);
}

inline uint32_t PopCount32(uint32_t V) {
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<uint32_t>(__builtin_popcount(V));
#else
    V = V - ((V >> 1) & 0x55555555u);
    V = (V & 0x33333333u) + ((V >> 2) & 0x33333333u);
    return (((V + (V >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24;
#endif
}

inline uint32_t Rlwinm(uint32_t V, uint32_t Sh, uint32_t Mb, uint32_t Me) {
    const uint32_t Rot = Rotl32(V, Sh);
    const uint32_t FromBegin = 0xFFFFFFFFu >> Mb;
    const uint32_t ThroughEnd = 0xFFFFFFFFu << (31u - Me);
    const uint32_t Mask = Mb <= Me ? (FromBegin & ThroughEnd) : (FromBegin | ThroughEnd);
    return Rot & Mask;
}

inline uint32_t AddCi32(uint32_t A, uint32_t B, uint32_t Cin) {
    return A + B + (Cin & 1u);
}

inline uint32_t CarryOut32(uint32_t A, uint32_t B, uint32_t Cin) {
    return static_cast<uint32_t>((uint64_t(A) + B + (Cin & 1u)) >> 32);
}

inline uint32_t SrawResult(uint32_t V, uint32_t Amount) {
    const uint32_t N = Amount & 63u;
    return N >= 32u ? static_cast<uint32_t>(static_cast<int32_t>(V) >> 31)
                    : static_cast<uint32_t>(static_cast<int32_t>(V) >> N);
}

inline uint32_t SrawCarry(uint32_t V, uint32_t Amount) {
    const uint32_t N = Amount & 63u;
    if (N == 0) return 0;
    const uint32_t Lost = N >= 32u ? V : (V & ((1u << N) - 1u));
    return (static_cast<int32_t>(V) < 0 && Lost != 0) ? 1u : 0u;
}

inline uint32_t CmpS32(uint32_t A, uint32_t B) {
    const int32_t Sa = static_cast<int32_t>(A);
    const int32_t Sb = static_cast<int32_t>(B);
    return Sa < Sb ? 8u : Sa > Sb ? 4u : 2u;
}

inline uint32_t CmpU32(uint32_t A, uint32_t B) {
    return A < B ? 8u : A > B ? 4u : 2u;
}

inline uint32_t CmpF64(double A, double B) {
    if (A < B) return 8u;
    if (A > B) return 4u;
    if (A == B) return 2u;
    return 1u;
}

inline float FlushDenormal(float F) {
    uint32_t Bits = 0;
    std::memcpy(&Bits, &F, sizeof(Bits));
    if ((Bits & 0x7F800000u) == 0) Bits &= 0x80000000u;
    std::memcpy(&F, &Bits, sizeof(F));
    return F;
}

inline double FRound(double V) {
    return static_cast<double>(FlushDenormal(static_cast<float>(V)));
}

inline uint32_t FprLowWord(double Value) {
    uint64_t Bits = 0;
    std::memcpy(&Bits, &Value, sizeof(Bits));
    return static_cast<uint32_t>(Bits);
}

inline void Fctiwz(CPUState* Cpu, double& Destination, double Source, bool Record) {
    uint64_t SourceBits = 0;
    std::memcpy(&SourceBits, &Source, sizeof(SourceBits));
    const bool Nan = (SourceBits & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull;
    const bool Snan = Nan && !(SourceBits & 0x0008000000000000ull);
    const bool Invalid = Nan || Source > 2147483647.0 || Source < -2147483648.0;
    const uint32_t Previous = Cpu->fpscr;
    Cpu->fpscr &= ~0x00060000u;
    uint32_t Word = 0;
    if (Invalid) {
        Cpu->fpscr |= 0x00000100u;
        if (Snan) Cpu->fpscr |= 0x01000000u;
        Word = !Nan && Source > 0.0 ? 0x7FFFFFFFu : 0x80000000u;
    } else {
        const double Integral = std::trunc(Source);
        Word = static_cast<uint32_t>(static_cast<int32_t>(Integral));
        if (Integral != Source) Cpu->fpscr |= 0x02020000u;
    }
    if (Invalid && (Previous & 0x80u)) {
        Cpu->fpscr = (Cpu->fpscr & ~0x0001F000u) | 0x00011000u;
    } else {
        const uint64_t Payload = 0xFFF8000000000000ull | Word;
        std::memcpy(&Destination, &Payload, sizeof(Payload));
    }
    if ((Cpu->fpscr & ~Previous) & 0x1FF80700u) Cpu->fpscr |= 0x80000000u;
    Cpu->fpscr &= ~0x60000000u;
    if (Cpu->fpscr & 0x01F80700u) Cpu->fpscr |= 0x20000000u;
    if (((Cpu->fpscr & 0x20000000u) && (Cpu->fpscr & 0x80u)) || ((Cpu->fpscr & 0x10000000u) && (Cpu->fpscr & 0x40u)) ||
        ((Cpu->fpscr & 0x08000000u) && (Cpu->fpscr & 0x20u)) || ((Cpu->fpscr & 0x04000000u) && (Cpu->fpscr & 0x10u)) ||
        ((Cpu->fpscr & 0x02000000u) && (Cpu->fpscr & 0x08u))) {
        Cpu->fpscr |= 0x40000000u;
    }
    if (Record) Cpu->cr[1] = (Cpu->fpscr >> 28) & 15u;
}

inline void InitThreadGqrs(CPUState* Cpu) {
    for (auto& G : Cpu->gqr) G = 0;
    Cpu->gqr[2] = 0x40004u;
    Cpu->gqr[3] = 0x50005u;
    Cpu->gqr[4] = 0x60006u;
    Cpu->gqr[5] = 0x70007u;
}

} // namespace SplatPortEngine::Runtime
