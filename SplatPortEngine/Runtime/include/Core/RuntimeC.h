#pragma once

#include "CpuState.hpp"
#include "MemoryLayout.hpp"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

#ifdef __cplusplus
#define SPLAT_EXTERN_C extern "C"
#define SPLAT_MAY_THROW noexcept(false)
#define SPLAT_RESTRICT __restrict
#else
#define SPLAT_EXTERN_C extern
#define SPLAT_MAY_THROW
#define SPLAT_RESTRICT restrict
#endif

#ifndef SPLAT_NOINLINE
#if defined(_MSC_VER)
#define SPLAT_NOINLINE __declspec(noinline)
#else
#define SPLAT_NOINLINE __attribute__((noinline))
#endif
#endif

#ifndef SPLAT_GUEST_BODY
#if defined(_MSC_VER)
#define SPLAT_GUEST_BODY __declspec(noinline)
#elif defined(__has_attribute)
#if __has_attribute(noipa)
#define SPLAT_GUEST_BODY __attribute__((noinline, noipa))
#elif __has_attribute(noclone)
#define SPLAT_GUEST_BODY __attribute__((noinline, noclone))
#else
#define SPLAT_GUEST_BODY __attribute__((noinline))
#endif
#else
#define SPLAT_GUEST_BODY __attribute__((noinline))
#endif
#endif

#ifndef SPLAT_UNREACHABLE
#if defined(_MSC_VER)
#define SPLAT_UNREACHABLE() __assume(0)
#else
#define SPLAT_UNREACHABLE() __builtin_unreachable()
#endif
#endif

#ifndef SPLAT_COVERAGE_FUNCTION
#define SPLAT_COVERAGE_FUNCTION(Entry) ((void)0)
#define SPLAT_COVERAGE_PC(Pc) ((void)0)
#define SPLAT_COVERAGE_EVENT(Kind, Owner, Pc) ((void)0)
#endif

typedef void (*SplatGuestHookFn)(CPUState* Cpu, uint32_t GuestAddr, HostFunc Original);

SPLAT_EXTERN_C void SplatLogOobRead(uint32_t Width, uint32_t Addr);
SPLAT_EXTERN_C bool SplatOverlayAccessible(const uint8_t* Mem);
SPLAT_EXTERN_C bool SplatNeedCheckedWrite(void);
SPLAT_EXTERN_C void SplatWriteMemory(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size);
SPLAT_EXTERN_C uint32_t SplatLwarxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr);
SPLAT_EXTERN_C void SplatStwcxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr, uint32_t Value);

SPLAT_EXTERN_C void SplatDispatchMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) SPLAT_MAY_THROW;
SPLAT_EXTERN_C void SplatCallIndirectMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) SPLAT_MAY_THROW;
SPLAT_EXTERN_C void SplatRegisterFunc(CPUState* Cpu, uint32_t GuestAddr, HostFunc Fn);
SPLAT_EXTERN_C void SplatRegisterGuestBody(uint32_t GuestAddr, void* Body, bool ManifestHooked);
SPLAT_EXTERN_C SplatGuestHookFn SplatGetGuestHook(uint32_t GuestAddr);

SPLAT_EXTERN_C const bool SplatPairedInlineEnabled;
SPLAT_EXTERN_C void SplatPsMem(CPUState* Cpu, uint8_t* Mem, uint32_t Word) SPLAT_MAY_THROW;
SPLAT_EXTERN_C void SplatTrap(CPUState* Cpu, uint32_t Word, uint32_t Pc) SPLAT_MAY_THROW;

#pragma pack(push, 1)
typedef struct SplatRaw16 {
    uint16_t Value;
} SplatRaw16;
typedef struct SplatRaw32 {
    uint32_t Value;
} SplatRaw32;
typedef struct SplatRaw64 {
    uint64_t Value;
} SplatRaw64;
#pragma pack(pop)

static inline uint8_t SplatLoad8Raw(const uint8_t* Mem, uint32_t Addr) {
    return *(const volatile uint8_t*)(Mem + Addr);
}
static inline uint16_t SplatLoad16Raw(const uint8_t* Mem, uint32_t Addr) {
    return ((const volatile SplatRaw16*)(Mem + Addr))->Value;
}
static inline uint32_t SplatLoad32Raw(const uint8_t* Mem, uint32_t Addr) {
    return ((const volatile SplatRaw32*)(Mem + Addr))->Value;
}
static inline uint64_t SplatLoad64Raw(const uint8_t* Mem, uint32_t Addr) {
    return ((const volatile SplatRaw64*)(Mem + Addr))->Value;
}

static inline void SplatStore8Raw(uint8_t* Mem, uint32_t Addr, uint8_t V) {
    *(volatile uint8_t*)(Mem + Addr) = V;
}
static inline void SplatStore16Raw(uint8_t* Mem, uint32_t Addr, uint16_t V) {
    ((volatile SplatRaw16*)(Mem + Addr))->Value = V;
}
static inline void SplatStore32Raw(uint8_t* Mem, uint32_t Addr, uint32_t V) {
    ((volatile SplatRaw32*)(Mem + Addr))->Value = V;
}
static inline void SplatStore64Raw(uint8_t* Mem, uint32_t Addr, uint64_t V) {
    ((volatile SplatRaw64*)(Mem + Addr))->Value = V;
}

static inline uint16_t SplatBswap16(uint16_t V) {
    return (uint16_t)((V << 8) | (V >> 8));
}
static inline uint32_t SplatBswap32(uint32_t V) {
#if defined(_MSC_VER)
    return _byteswap_ulong(V);
#else
    return __builtin_bswap32(V);
#endif
}
static inline uint64_t SplatBswap64(uint64_t V) {
#if defined(_MSC_VER)
    return _byteswap_uint64(V);
#else
    return __builtin_bswap64(V);
#endif
}

static inline bool SplatMemoryAccessible(const uint8_t* Mem, uint32_t Address, uint64_t Size) {
    if (!Mem || Size > SPLAT_ARENA_END) return false;
    const uint64_t End = (uint64_t)Address + Size;
    if (End <= SPLAT_APPLICATION_ARENA_END) return true;
    if (Address >= SPLAT_SHARED_DATA_BASE) return End <= (uint64_t)SPLAT_SHARED_DATA_BASE + SPLAT_SHARED_DATA_SIZE;
    if (Address >= SPLAT_MEM1_BASE) return End <= (uint64_t)SPLAT_MEM1_BASE + SPLAT_MEM1_SIZE;
    if (Address >= SPLAT_FG_FREE_BASE) return End <= (uint64_t)SPLAT_FG_FREE_BASE + SPLAT_FG_FREE_SIZE;
    return Address >= SPLAT_OVERLAY_BASE && End <= (uint64_t)SPLAT_OVERLAY_BASE + SPLAT_OVERLAY_SIZE &&
           SplatOverlayAccessible(Mem);
}

static inline bool SplatArenaAccess(const uint8_t* Mem, uint32_t Addr, uint32_t Size) {
#if defined(SPLATPORT_HYPER_OPTIMIZE)
    (void)Addr;
    (void)Size;
    return Mem != NULL;
#else
    return Mem != NULL && Addr <= SPLAT_APPLICATION_ARENA_END - Size;
#endif
}

static SPLAT_NOINLINE uint8_t SplatRead8Checked(uint8_t* Mem, uint32_t Addr) {
    if (!SplatMemoryAccessible(Mem, Addr, 1)) {
        SplatLogOobRead(8u, Addr);
        return 0;
    }
    return SplatLoad8Raw(Mem, Addr);
}
static SPLAT_NOINLINE uint16_t SplatRead16Checked(uint8_t* Mem, uint32_t Addr) {
    if (!SplatMemoryAccessible(Mem, Addr, 2)) {
        SplatLogOobRead(16u, Addr);
        return 0;
    }
    return SplatBswap16(SplatLoad16Raw(Mem, Addr));
}
static SPLAT_NOINLINE uint32_t SplatRead32Checked(uint8_t* Mem, uint32_t Addr) {
    if (!SplatMemoryAccessible(Mem, Addr, 4)) {
        SplatLogOobRead(32u, Addr);
        return 0;
    }
    return SplatBswap32(SplatLoad32Raw(Mem, Addr));
}
static SPLAT_NOINLINE uint64_t SplatRead64Checked(uint8_t* Mem, uint32_t Addr) {
    if (!SplatMemoryAccessible(Mem, Addr, 8)) {
        SplatLogOobRead(64u, Addr);
        return 0;
    }
    return SplatBswap64(SplatLoad64Raw(Mem, Addr));
}

static inline uint8_t SplatRead8(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    return SplatArenaAccess(Mem, Addr, 1) ? SplatLoad8Raw(Mem, Addr) : SplatRead8Checked(Mem, Addr);
}
static inline uint16_t SplatRead16(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    return SplatArenaAccess(Mem, Addr, 2) ? SplatBswap16(SplatLoad16Raw(Mem, Addr)) : SplatRead16Checked(Mem, Addr);
}
static inline uint32_t SplatRead32(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    return SplatArenaAccess(Mem, Addr, 4) ? SplatBswap32(SplatLoad32Raw(Mem, Addr)) : SplatRead32Checked(Mem, Addr);
}
static inline uint64_t SplatRead64(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    return SplatArenaAccess(Mem, Addr, 8) ? SplatBswap64(SplatLoad64Raw(Mem, Addr)) : SplatRead64Checked(Mem, Addr);
}
static inline double SplatReadF32(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    const uint32_t Bits = SplatRead32(Mem, Addr);
    float F;
    memcpy(&F, &Bits, sizeof(F));
    return (double)F;
}
static inline double SplatReadF64(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    const uint64_t Bits = SplatRead64(Mem, Addr);
    double D;
    memcpy(&D, &Bits, sizeof(D));
    return D;
}
static inline uint16_t SplatRead16Rev(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    return SplatLoad16Raw(Mem, Addr);
}
static inline uint32_t SplatRead32Rev(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    return SplatLoad32Raw(Mem, Addr);
}

static inline void SplatStoreBytes(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
#if !defined(SPLATPORT_HYPER_OPTIMIZE)
    if (SplatNeedCheckedWrite()) {
        SplatWriteMemory(Mem, Addr, Bytes, Size);
        return;
    }
#endif
    switch (Size) {
    case 1: SplatStore8Raw(Mem, Addr, *(const uint8_t*)Bytes); break;
    case 2: SplatStore16Raw(Mem, Addr, *(const uint16_t*)Bytes); break;
    case 4: SplatStore32Raw(Mem, Addr, *(const uint32_t*)Bytes); break;
    case 8: SplatStore64Raw(Mem, Addr, *(const uint64_t*)Bytes); break;
    default: {
        const uint8_t* Src = (const uint8_t*)Bytes;
        for (uint32_t I = 0; I < Size; ++I) SplatStore8Raw(Mem, Addr + I, Src[I]);
        break;
    }
    }
}

static inline void SplatZero32(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr) {
    if (SplatArenaAccess(Mem, Addr, 32)) {
        for (uint32_t Off = 0; Off < 32; Off += 4) SplatStore32Raw(Mem, Addr + Off, 0);
        return;
    }
    const uint8_t Zero[32] = {0};
    SplatWriteMemory(Mem, Addr, Zero, 32);
}

static inline void SplatWrite16Rev(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, uint16_t V) {
    SplatStoreBytes(Mem, Addr, &V, 2);
}
static inline void SplatWrite32Rev(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, uint32_t V) {
    SplatStoreBytes(Mem, Addr, &V, 4);
}

static SPLAT_NOINLINE void SplatWrite8Checked(uint8_t* Mem, uint32_t Addr, uint8_t V) {
    if (!SplatMemoryAccessible(Mem, Addr, 1)) return;
    SplatWriteMemory(Mem, Addr, &V, 1);
}
static SPLAT_NOINLINE void SplatWrite16Checked(uint8_t* Mem, uint32_t Addr, uint16_t V) {
    if (!SplatMemoryAccessible(Mem, Addr, 2)) return;
    const uint16_t Be = SplatBswap16(V);
    SplatWriteMemory(Mem, Addr, &Be, 2);
}
static SPLAT_NOINLINE void SplatWrite32Checked(uint8_t* Mem, uint32_t Addr, uint32_t V) {
    if (!SplatMemoryAccessible(Mem, Addr, 4)) return;
    const uint32_t Be = SplatBswap32(V);
    SplatWriteMemory(Mem, Addr, &Be, 4);
}
static SPLAT_NOINLINE void SplatWrite64Checked(uint8_t* Mem, uint32_t Addr, uint64_t V) {
    if (!SplatMemoryAccessible(Mem, Addr, 8)) return;
    const uint64_t Be = SplatBswap64(V);
    SplatWriteMemory(Mem, Addr, &Be, 8);
}

static inline void SplatWrite8(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, uint8_t V) {
    if (SplatArenaAccess(Mem, Addr, 1))
        SplatStoreBytes(Mem, Addr, &V, 1);
    else
        SplatWrite8Checked(Mem, Addr, V);
}
static inline void SplatWrite16(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, uint16_t V) {
    if (SplatArenaAccess(Mem, Addr, 2)) {
        const uint16_t Be = SplatBswap16(V);
        SplatStoreBytes(Mem, Addr, &Be, 2);
    } else {
        SplatWrite16Checked(Mem, Addr, V);
    }
}
static inline void SplatWrite32(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, uint32_t V) {
    if (SplatArenaAccess(Mem, Addr, 4)) {
        const uint32_t Be = SplatBswap32(V);
        SplatStoreBytes(Mem, Addr, &Be, 4);
    } else {
        SplatWrite32Checked(Mem, Addr, V);
    }
}
static inline void SplatWrite64(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, uint64_t V) {
    if (SplatArenaAccess(Mem, Addr, 8)) {
        const uint64_t Be = SplatBswap64(V);
        SplatStoreBytes(Mem, Addr, &Be, 8);
    } else {
        SplatWrite64Checked(Mem, Addr, V);
    }
}
static inline void SplatWriteF32(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, double D) {
    const float F = (float)D;
    uint32_t Bits = 0;
    memcpy(&Bits, &F, sizeof(Bits));
    SplatWrite32(Mem, Addr, Bits);
}
static inline void SplatWriteF64(uint8_t* SPLAT_RESTRICT Mem, uint32_t Addr, double D) {
    uint64_t Bits = 0;
    memcpy(&Bits, &D, sizeof(Bits));
    SplatWrite64(Mem, Addr, Bits);
}

static inline uint32_t SplatDivW(uint32_t A, uint32_t B) {
    if (B == 0) return (int32_t)A < 0 ? 0xFFFFFFFFu : 0u;
    if (A == 0x80000000u && B == 0xFFFFFFFFu) return 0xFFFFFFFFu;
    return (uint32_t)((int32_t)A / (int32_t)B);
}
static inline uint32_t SplatDivWu(uint32_t A, uint32_t B) {
    return B ? A / B : 0u;
}
static inline uint32_t SplatAbs32(uint32_t V) {
    return (uint32_t)abs((int32_t)V);
}
static inline uint32_t SplatRotl32(uint32_t V, uint32_t N) {
    N &= 31u;
    return (V << N) | (V >> ((32u - N) & 31u));
}
static inline uint32_t SplatRotr32(uint32_t V, uint32_t N) {
    N &= 31u;
    return (V >> N) | (V << ((32u - N) & 31u));
}
static inline uint32_t SplatClz32(uint32_t V) {
    if (V == 0) return 32u;
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_clz(V);
#elif defined(_MSC_VER)
    unsigned long Index = 0;
    _BitScanReverse(&Index, V);
    return 31u - (uint32_t)Index;
#else
    uint32_t N = 0;
    while (!(V & 0x80000000u)) {
        ++N;
        V <<= 1;
    }
    return N;
#endif
}
static inline uint32_t SplatClo32(uint32_t V) {
    return SplatClz32(~V);
}
static inline uint32_t SplatPopCount32(uint32_t V) {
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_popcount(V);
#else
    V = V - ((V >> 1) & 0x55555555u);
    V = (V & 0x33333333u) + ((V >> 2) & 0x33333333u);
    return (((V + (V >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24;
#endif
}
static inline uint32_t SplatRlwinm(uint32_t V, uint32_t Sh, uint32_t Mb, uint32_t Me) {
    const uint32_t Rot = SplatRotl32(V, Sh);
    const uint32_t FromBegin = 0xFFFFFFFFu >> Mb;
    const uint32_t ThroughEnd = 0xFFFFFFFFu << (31u - Me);
    const uint32_t Mask = Mb <= Me ? (FromBegin & ThroughEnd) : (FromBegin | ThroughEnd);
    return Rot & Mask;
}
static inline uint32_t SplatAddCi32(uint32_t A, uint32_t B, uint32_t Cin) {
    return A + B + (Cin & 1u);
}
static inline uint32_t SplatCarryOut32(uint32_t A, uint32_t B, uint32_t Cin) {
    return (uint32_t)(((uint64_t)A + B + (Cin & 1u)) >> 32);
}
static inline uint32_t SplatSrawResult(uint32_t V, uint32_t Amount) {
    const uint32_t N = Amount & 63u;
    return N >= 32u ? (uint32_t)((int32_t)V >> 31) : (uint32_t)((int32_t)V >> N);
}
static inline uint32_t SplatSrawCarry(uint32_t V, uint32_t Amount) {
    const uint32_t N = Amount & 63u;
    if (N == 0) return 0;
    const uint32_t Lost = N >= 32u ? V : (V & ((1u << N) - 1u));
    return ((int32_t)V < 0 && Lost != 0) ? 1u : 0u;
}
static inline uint32_t SplatCmpS32(uint32_t A, uint32_t B) {
    const int32_t Sa = (int32_t)A;
    const int32_t Sb = (int32_t)B;
    return Sa < Sb ? 8u : Sa > Sb ? 4u : 2u;
}
static inline uint32_t SplatCmpU32(uint32_t A, uint32_t B) {
    return A < B ? 8u : A > B ? 4u : 2u;
}
static inline uint32_t SplatCmpF64(double A, double B) {
    if (A < B) return 8u;
    if (A > B) return 4u;
    if (A == B) return 2u;
    return 1u;
}
static inline float SplatFlushDenormal(float F) {
    uint32_t Bits = 0;
    memcpy(&Bits, &F, sizeof(Bits));
    if ((Bits & 0x7F800000u) == 0) Bits &= 0x80000000u;
    memcpy(&F, &Bits, sizeof(F));
    return F;
}
static inline double SplatFRound(double V) {
    return (double)SplatFlushDenormal((float)V);
}
static inline uint32_t SplatFprLowWord(double Value) {
    uint64_t Bits = 0;
    memcpy(&Bits, &Value, sizeof(Bits));
    return (uint32_t)Bits;
}
static inline void SplatFctiwzPtr(CPUState* Cpu, double* Destination, double Source, bool Record) {
    uint64_t SourceBits = 0;
    memcpy(&SourceBits, &Source, sizeof(SourceBits));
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
        const double Integral = trunc(Source);
        Word = (uint32_t)(int32_t)Integral;
        if (Integral != Source) Cpu->fpscr |= 0x02020000u;
    }
    if (Invalid && (Previous & 0x80u)) {
        Cpu->fpscr = (Cpu->fpscr & ~0x0001F000u) | 0x00011000u;
    } else {
        const uint64_t Payload = 0xFFF8000000000000ull | Word;
        memcpy(Destination, &Payload, sizeof(Payload));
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
static inline void SplatInitThreadGqrs(CPUState* Cpu) {
    for (int I = 0; I < 8; ++I) Cpu->gqr[I] = 0;
    Cpu->gqr[2] = 0x40004u;
    Cpu->gqr[3] = 0x50005u;
    Cpu->gqr[4] = 0x60006u;
    Cpu->gqr[5] = 0x70007u;
}

static inline int SplatPsqSignedScale(uint32_t Scale) {
    const int E = (int)(Scale & 0x3Fu);
    return E - ((E & 32) << 1);
}
static inline double SplatPsqFactor(uint32_t Scale, bool Store) {
    const int K = SplatPsqSignedScale(Scale);
    const uint64_t Bits = (uint64_t)(1023 + (Store ? K : -K)) << 52;
    double F = 1.0;
    memcpy(&F, &Bits, sizeof(F));
    return F;
}
static inline void SplatPsqStoreInt(uint8_t* SPLAT_RESTRICT Mem, uint32_t Ea, double V, double Factor, int32_t Lo,
                                    int32_t Hi, bool Wide) {
    uint64_t Bits = 0;
    memcpy(&Bits, &V, sizeof(Bits));
    int32_t Q = 0;
    if ((Bits & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull) {
        Q = (Bits >> 63) ? Lo : Hi;
    } else {
        const double Scaled = V * Factor;
        Q = Scaled < (double)Lo ? Lo : Scaled > (double)Hi ? Hi : (int32_t)Scaled;
    }
    if (Wide)
        SplatWrite16(Mem, Ea, (uint16_t)Q);
    else
        SplatWrite8(Mem, Ea, (uint8_t)Q);
}
static inline void SplatPsqStoreFloat(uint8_t* SPLAT_RESTRICT Mem, uint32_t Ea, double V) {
    uint64_t Bits = 0;
    memcpy(&Bits, &V, sizeof(Bits));
    if (((Bits >> 52) & 2047u) <= 896u) {
        SplatWrite32(Mem, Ea, (uint32_t)(Bits >> 32) & 0x80000000u);
    } else {
        SplatWriteF32(Mem, Ea, V);
    }
}

static inline void SplatPsqLoad(CPUState* Cpu, uint8_t* SPLAT_RESTRICT Mem, uint32_t W, uint32_t D, uint32_t A,
                                int32_t Disp, uint32_t GqrIdx, int SingleLane, int Update) {
    if (!SplatPairedInlineEnabled) {
        SplatPsMem(Cpu, Mem, W);
        return;
    }
    const uint32_t Gqr = Cpu->gqr[GqrIdx];
    const uint32_t Type = (Gqr >> 16) & 7u;
    const uint32_t Scale = (Gqr >> 24) & 0x3Fu;
    const uint32_t Ea = ((Update || A) ? Cpu->r[A] : 0u) + (uint32_t)Disp;
    const double Factor = Type == 0u ? 1.0 : SplatPsqFactor(Scale, false);
    switch (Type) {
    case 0:
        Cpu->f[D] = SplatReadF32(Mem, Ea);
        Cpu->ps1[D] = SingleLane ? 1.0 : SplatReadF32(Mem, Ea + 4u);
        break;
    case 4:
        Cpu->f[D] = (double)SplatRead8(Mem, Ea) * Factor;
        Cpu->ps1[D] = SingleLane ? 1.0 : (double)SplatRead8(Mem, Ea + 1u) * Factor;
        break;
    case 5:
        Cpu->f[D] = (double)SplatRead16(Mem, Ea) * Factor;
        Cpu->ps1[D] = SingleLane ? 1.0 : (double)SplatRead16(Mem, Ea + 2u) * Factor;
        break;
    case 6:
        Cpu->f[D] = (double)(int8_t)SplatRead8(Mem, Ea) * Factor;
        Cpu->ps1[D] = SingleLane ? 1.0 : (double)(int8_t)SplatRead8(Mem, Ea + 1u) * Factor;
        break;
    case 7:
        Cpu->f[D] = (double)(int16_t)SplatRead16(Mem, Ea) * Factor;
        Cpu->ps1[D] = SingleLane ? 1.0 : (double)(int16_t)SplatRead16(Mem, Ea + 2u) * Factor;
        break;
    default: SplatPsMem(Cpu, Mem, W); return;
    }
    if (Update) Cpu->r[A] = Ea;
}

static inline void SplatPsqStoreOne(uint8_t* SPLAT_RESTRICT Mem, uint32_t Type, double Factor, uint32_t Address,
                                    double Value) {
    switch (Type) {
    case 0: SplatPsqStoreFloat(Mem, Address, Value); break;
    case 4: SplatPsqStoreInt(Mem, Address, Value, Factor, 0, 255, false); break;
    case 5: SplatPsqStoreInt(Mem, Address, Value, Factor, 0, 65535, true); break;
    case 6: SplatPsqStoreInt(Mem, Address, Value, Factor, -128, 127, false); break;
    case 7: SplatPsqStoreInt(Mem, Address, Value, Factor, -32768, 32767, true); break;
    default: break;
    }
}

static inline void SplatPsqStore(CPUState* Cpu, uint8_t* SPLAT_RESTRICT Mem, uint32_t W, uint32_t D, uint32_t A,
                                 int32_t Disp, uint32_t GqrIdx, int SingleLane, int Update) {
    if (!SplatPairedInlineEnabled) {
        SplatPsMem(Cpu, Mem, W);
        return;
    }
    const uint32_t Gqr = Cpu->gqr[GqrIdx];
    const uint32_t Type = Gqr & 7u;
    const uint32_t Scale = (Gqr >> 8) & 0x3Fu;
    const uint32_t Ea = ((Update || A) ? Cpu->r[A] : 0u) + (uint32_t)Disp;
    if (Type != 0u && Type < 4u) {
        SplatPsMem(Cpu, Mem, W);
        return;
    }
    const double Factor = Type == 0u ? 1.0 : SplatPsqFactor(Scale, true);
    SplatPsqStoreOne(Mem, Type, Factor, Ea, Cpu->f[D]);
    if (!SingleLane) {
        SplatPsqStoreOne(Mem, Type, Factor, Ea + (Type == 0u ? 4u : ((Type & 1u) ? 2u : 1u)), Cpu->ps1[D]);
    }
    if (Update) Cpu->r[A] = Ea;
}

static inline void SplatPsCommit(CPUState* Cpu, uint32_t D, double P0, double P1, int Flush0, int Flush1, int Rc) {
    Cpu->f[D] = Flush0 ? (double)SplatFlushDenormal((float)P0) : (double)(float)P0;
    Cpu->ps1[D] = Flush1 ? (double)SplatFlushDenormal((float)P1) : (double)(float)P1;
    if (Rc) Cpu->cr[1] = (Cpu->fpscr >> 28) & 15u;
}

#define SPLAT_DEFINE_PS_OP(Name, Flush0, Flush1, Expr0, Expr1)                                                         \
    static inline void Name(CPUState* Cpu, uint8_t* SPLAT_RESTRICT Mem, uint32_t W, uint32_t D, uint32_t A,            \
                            uint32_t B, uint32_t C, int Rc) {                                                          \
        if (!SplatPairedInlineEnabled) {                                                                               \
            SplatPsMem(Cpu, Mem, W);                                                                                   \
            return;                                                                                                    \
        }                                                                                                              \
        const double A0 = Cpu->f[A], A1 = Cpu->ps1[A];                                                                 \
        const double B0 = Cpu->f[B], B1 = Cpu->ps1[B];                                                                 \
        const double C0 = Cpu->f[C], C1 = Cpu->ps1[C];                                                                 \
        (void)A1;                                                                                                      \
        (void)B0;                                                                                                      \
        (void)B1;                                                                                                      \
        (void)C0;                                                                                                      \
        (void)C1;                                                                                                      \
        SplatPsCommit(Cpu, D, (Expr0), (Expr1), (Flush0), (Flush1), Rc);                                               \
    }

SPLAT_DEFINE_PS_OP(SplatPsSum0, 1, 0, A0 + B1, C1)
SPLAT_DEFINE_PS_OP(SplatPsSum1, 0, 1, C0, A0 + B1)
SPLAT_DEFINE_PS_OP(SplatPsMuls0, 1, 1, A0 * C0, A1 * C0)
SPLAT_DEFINE_PS_OP(SplatPsMuls1, 1, 1, A0 * C1, A1 * C1)
SPLAT_DEFINE_PS_OP(SplatPsMadds0, 1, 1, fma(A0, C0, B0), fma(A1, C0, B1))
SPLAT_DEFINE_PS_OP(SplatPsMadds1, 1, 1, fma(A0, C1, B0), fma(A1, C1, B1))
SPLAT_DEFINE_PS_OP(SplatPsSub, 1, 1, A0 - B0, A1 - B1)
SPLAT_DEFINE_PS_OP(SplatPsAdd, 1, 1, A0 + B0, A1 + B1)
SPLAT_DEFINE_PS_OP(SplatPsMul, 1, 1, A0 * C0, A1 * C1)
SPLAT_DEFINE_PS_OP(SplatPsMsub, 1, 1, fma(A0, C0, -B0), fma(A1, C1, -B1))
SPLAT_DEFINE_PS_OP(SplatPsMadd, 1, 1, fma(A0, C0, B0), fma(A1, C1, B1))
#undef SPLAT_DEFINE_PS_OP
