#pragma once

#include "Core/MemorySwap.hpp"
#include "Core/Reservations.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"

#include <cstdint>
#include <cstring>

#if defined(_MSC_VER)
#include <intrin.h>
#define SPLAT_NOINLINE __declspec(noinline)
#else
#define SPLAT_NOINLINE __attribute__((noinline))
#endif

namespace SplatPortEngine::Runtime {

inline bool MemoryAccessible(const uint8_t* Mem, uint32_t Address, uint64_t Size) {
    namespace MemMap = Common::MemoryLayout;
    if (!Mem || Size > MemMap::ArenaEnd) return false;
    const uint64_t End = uint64_t(Address) + Size;
    if (End <= MemMap::ApplicationArenaEnd) return true;
    if (Address >= MemMap::SharedDataBase) return End <= uint64_t(MemMap::SharedDataBase) + MemMap::SharedDataSize;
    if (Address >= MemMap::Mem1Base) return End <= uint64_t(MemMap::Mem1Base) + MemMap::Mem1Size;
    if (Address >= MemMap::FgFreeBase) return End <= uint64_t(MemMap::FgFreeBase) + MemMap::FgFreeSize;
    return Address >= MemMap::OverlayBase && End <= uint64_t(MemMap::OverlayBase) + MemMap::OverlaySize &&
           OverlayAccessible(Mem);
}

inline bool ArenaAccess(const uint8_t* Mem, uint32_t Addr, uint32_t Size) {
#if defined(SPLATPORT_HYPER_OPTIMIZE)
    (void)Addr;
    (void)Size;
    return Mem != nullptr;
#else
    return Mem != nullptr && Addr <= Common::MemoryLayout::ApplicationArenaEnd - Size;
#endif
}

static SPLAT_NOINLINE uint8_t Read8Checked(uint8_t* Mem, uint32_t Addr) {
    if (!MemoryAccessible(Mem, Addr, 1)) {
        Utils::TraceLog(Utils::LogLevel::Info, "runtime", "OOB read8 addr=0x%08X", Addr);
        return 0;
    }
    return Load8Raw(Mem, Addr);
}
static SPLAT_NOINLINE uint16_t Read16Checked(uint8_t* Mem, uint32_t Addr) {
    if (!MemoryAccessible(Mem, Addr, 2)) {
        Utils::TraceLog(Utils::LogLevel::Info, "runtime", "OOB read16 addr=0x%08X", Addr);
        return 0;
    }
    return Bswap16(Load16Raw(Mem, Addr));
}
static SPLAT_NOINLINE uint32_t Read32Checked(uint8_t* Mem, uint32_t Addr) {
    if (!MemoryAccessible(Mem, Addr, 4)) {
        Utils::TraceLog(Utils::LogLevel::Info, "runtime", "OOB read32 addr=0x%08X", Addr);
        return 0;
    }
    return Bswap32(Load32Raw(Mem, Addr));
}
static SPLAT_NOINLINE uint64_t Read64Checked(uint8_t* Mem, uint32_t Addr) {
    if (!MemoryAccessible(Mem, Addr, 8)) {
        Utils::TraceLog(Utils::LogLevel::Info, "runtime", "OOB read64 addr=0x%08X", Addr);
        return 0;
    }
    return Bswap64(Load64Raw(Mem, Addr));
}

inline uint8_t Read8(uint8_t* __restrict Mem, uint32_t Addr) {
    return ArenaAccess(Mem, Addr, 1) ? Load8Raw(Mem, Addr) : Read8Checked(Mem, Addr);
}
inline uint16_t Read16(uint8_t* __restrict Mem, uint32_t Addr) {
    return ArenaAccess(Mem, Addr, 2) ? Bswap16(Load16Raw(Mem, Addr)) : Read16Checked(Mem, Addr);
}
inline uint32_t Read32(uint8_t* __restrict Mem, uint32_t Addr) {
    return ArenaAccess(Mem, Addr, 4) ? Bswap32(Load32Raw(Mem, Addr)) : Read32Checked(Mem, Addr);
}
inline uint64_t Read64(uint8_t* __restrict Mem, uint32_t Addr) {
    return ArenaAccess(Mem, Addr, 8) ? Bswap64(Load64Raw(Mem, Addr)) : Read64Checked(Mem, Addr);
}
inline double ReadF32(uint8_t* __restrict Mem, uint32_t Addr) {
    const uint32_t Bits = Read32(Mem, Addr);
    float F;
    std::memcpy(&F, &Bits, sizeof(F));
    return static_cast<double>(F);
}
inline double ReadF64(uint8_t* __restrict Mem, uint32_t Addr) {
    const uint64_t Bits = Read64(Mem, Addr);
    double D;
    std::memcpy(&D, &Bits, sizeof(D));
    return D;
}
inline uint16_t Read16Rev(uint8_t* __restrict Mem, uint32_t Addr) {
    return Load16Raw(Mem, Addr);
}
inline uint32_t Read32Rev(uint8_t* __restrict Mem, uint32_t Addr) {
    return Load32Raw(Mem, Addr);
}

inline void StoreBytes(uint8_t* __restrict Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
#if !defined(SPLATPORT_HYPER_OPTIMIZE)
#if defined(_WIN32)
    if (ThreadWriteObserved || StrictReservationsActive.load(std::memory_order_relaxed)) {
        WriteMemory(Mem, Addr, Bytes, Size);
        return;
    }
#else
    if (StrictReservationsActive.load(std::memory_order_relaxed)) {
        WriteMemory(Mem, Addr, Bytes, Size);
        return;
    }
#endif
#endif
    switch (Size) {
    case 1: Store8Raw(Mem, Addr, *static_cast<const uint8_t*>(Bytes)); break;
    case 2: Store16Raw(Mem, Addr, *static_cast<const uint16_t*>(Bytes)); break;
    case 4: Store32Raw(Mem, Addr, *static_cast<const uint32_t*>(Bytes)); break;
    case 8: Store64Raw(Mem, Addr, *static_cast<const uint64_t*>(Bytes)); break;
    default: {
        const auto* Src = static_cast<const uint8_t*>(Bytes);
        for (uint32_t I = 0; I < Size; ++I) Store8Raw(Mem, Addr + I, Src[I]);
        break;
    }
    }
}

inline void Zero32(uint8_t* __restrict Mem, uint32_t Addr) {
    if (ArenaAccess(Mem, Addr, 32)) {
        for (uint32_t Off = 0; Off < 32; Off += 4) Store32Raw(Mem, Addr + Off, 0);
        return;
    }
    const uint8_t Zero[32]{};
    WriteMemory(Mem, Addr, Zero, 32);
}

inline void Write16Rev(uint8_t* __restrict Mem, uint32_t Addr, uint16_t V) {
    StoreBytes(Mem, Addr, &V, 2);
}
inline void Write32Rev(uint8_t* __restrict Mem, uint32_t Addr, uint32_t V) {
    StoreBytes(Mem, Addr, &V, 4);
}

static SPLAT_NOINLINE void Write8Checked(uint8_t* Mem, uint32_t Addr, uint8_t V) {
    if (!MemoryAccessible(Mem, Addr, 1)) return;
    WriteMemory(Mem, Addr, &V, 1);
}
static SPLAT_NOINLINE void Write16Checked(uint8_t* Mem, uint32_t Addr, uint16_t V) {
    if (!MemoryAccessible(Mem, Addr, 2)) return;
    const uint16_t Be = Bswap16(V);
    WriteMemory(Mem, Addr, &Be, 2);
}
static SPLAT_NOINLINE void Write32Checked(uint8_t* Mem, uint32_t Addr, uint32_t V) {
    if (!MemoryAccessible(Mem, Addr, 4)) return;
    const uint32_t Be = Bswap32(V);
    WriteMemory(Mem, Addr, &Be, 4);
}
static SPLAT_NOINLINE void Write64Checked(uint8_t* Mem, uint32_t Addr, uint64_t V) {
    if (!MemoryAccessible(Mem, Addr, 8)) return;
    const uint64_t Be = Bswap64(V);
    WriteMemory(Mem, Addr, &Be, 8);
}

inline void Write8(uint8_t* __restrict Mem, uint32_t Addr, uint8_t V) {
    if (ArenaAccess(Mem, Addr, 1))
        StoreBytes(Mem, Addr, &V, 1);
    else
        Write8Checked(Mem, Addr, V);
}
inline void Write16(uint8_t* __restrict Mem, uint32_t Addr, uint16_t V) {
    if (ArenaAccess(Mem, Addr, 2)) {
        const uint16_t Be = Bswap16(V);
        StoreBytes(Mem, Addr, &Be, 2);
    } else {
        Write16Checked(Mem, Addr, V);
    }
}
inline void Write32(uint8_t* __restrict Mem, uint32_t Addr, uint32_t V) {
    if (ArenaAccess(Mem, Addr, 4)) {
        const uint32_t Be = Bswap32(V);
        StoreBytes(Mem, Addr, &Be, 4);
    } else {
        Write32Checked(Mem, Addr, V);
    }
}
inline void Write64(uint8_t* __restrict Mem, uint32_t Addr, uint64_t V) {
    if (ArenaAccess(Mem, Addr, 8)) {
        const uint64_t Be = Bswap64(V);
        StoreBytes(Mem, Addr, &Be, 8);
    } else {
        Write64Checked(Mem, Addr, V);
    }
}
inline void WriteF32(uint8_t* __restrict Mem, uint32_t Addr, double D) {
    const float F = static_cast<float>(D);
    uint32_t Bits = 0;
    std::memcpy(&Bits, &F, sizeof(Bits));
    Write32(Mem, Addr, Bits);
}
inline void WriteF64(uint8_t* __restrict Mem, uint32_t Addr, double D) {
    uint64_t Bits = 0;
    std::memcpy(&Bits, &D, sizeof(Bits));
    Write64(Mem, Addr, Bits);
}

} // namespace SplatPortEngine::Runtime
