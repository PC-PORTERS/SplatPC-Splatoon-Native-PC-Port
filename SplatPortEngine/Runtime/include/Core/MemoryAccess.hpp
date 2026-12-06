#pragma once

#include "Core/MemorySwap.hpp"
#include "Core/Reservations.hpp"
#include "Core/RuntimeC.h"

#include <cstdint>

namespace SplatPortEngine::Runtime {

inline bool MemoryAccessible(const uint8_t* Mem, uint32_t Address, uint64_t Size) {
    return SplatMemoryAccessible(Mem, Address, Size);
}

inline bool ArenaAccess(const uint8_t* Mem, uint32_t Addr, uint32_t Size) {
    return SplatArenaAccess(Mem, Addr, Size);
}

inline uint8_t Read8(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatRead8(Mem, Addr);
}
inline uint16_t Read16(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatRead16(Mem, Addr);
}
inline uint32_t Read32(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatRead32(Mem, Addr);
}
inline uint64_t Read64(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatRead64(Mem, Addr);
}
inline double ReadF32(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatReadF32(Mem, Addr);
}
inline double ReadF64(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatReadF64(Mem, Addr);
}
inline uint16_t Read16Rev(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatRead16Rev(Mem, Addr);
}
inline uint32_t Read32Rev(uint8_t* __restrict Mem, uint32_t Addr) {
    return SplatRead32Rev(Mem, Addr);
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
    SplatZero32(Mem, Addr);
}
inline void Write16Rev(uint8_t* __restrict Mem, uint32_t Addr, uint16_t V) {
    SplatWrite16Rev(Mem, Addr, V);
}
inline void Write32Rev(uint8_t* __restrict Mem, uint32_t Addr, uint32_t V) {
    SplatWrite32Rev(Mem, Addr, V);
}
inline void Write8(uint8_t* __restrict Mem, uint32_t Addr, uint8_t V) {
    SplatWrite8(Mem, Addr, V);
}
inline void Write16(uint8_t* __restrict Mem, uint32_t Addr, uint16_t V) {
    SplatWrite16(Mem, Addr, V);
}
inline void Write32(uint8_t* __restrict Mem, uint32_t Addr, uint32_t V) {
    SplatWrite32(Mem, Addr, V);
}
inline void Write64(uint8_t* __restrict Mem, uint32_t Addr, uint64_t V) {
    SplatWrite64(Mem, Addr, V);
}
inline void WriteF32(uint8_t* __restrict Mem, uint32_t Addr, double D) {
    SplatWriteF32(Mem, Addr, D);
}
inline void WriteF64(uint8_t* __restrict Mem, uint32_t Addr, double D) {
    SplatWriteF64(Mem, Addr, D);
}

} // namespace SplatPortEngine::Runtime
