#pragma once

#include "SplatModApi.hpp"

#include <cstdint>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace SplatPortEngine::Mods::CinemaCamera {

inline constexpr uint32_t HeapBase = 0x28000000u;
inline constexpr uint32_t HeapEnd = 0x68000000u;

inline float ReadGuestF32(const uint8_t* Mem, uint32_t Addr) {
    return splatmod_read_f32(Mem, Addr);
}

inline void WriteGuestF32(uint8_t* Mem, uint32_t Addr, float Value) {
    splatmod_write_f32(Mem, Addr, Value);
}

template <typename VisitorFn>
inline void ForEachHeapRegion(const SplatModHost* Host, const uint8_t* Mem, VisitorFn&& Visitor) {
    if (!Mem) return;

#if defined(_WIN32)
    (void)Host;
    const uint8_t* Cursor = Mem + HeapBase;
    const uint8_t* End = Mem + HeapEnd;
    MEMORY_BASIC_INFORMATION Info{};

    while (Cursor < End && VirtualQuery(Cursor, &Info, sizeof(Info)) == sizeof(Info)) {
        const auto* Base = static_cast<const uint8_t*>(Info.BaseAddress);
        const uint8_t* Stop = Base + Info.RegionSize;
        if (Base < Cursor) Base = Cursor;
        if (Stop > End) Stop = End;
        Cursor = Stop;

        const bool Readable = (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0;
        if (Info.State == MEM_COMMIT && Readable) {
            Visitor(static_cast<uint32_t>(Base - Mem), static_cast<uint32_t>(Stop - Mem));
        }
    }
#else
    constexpr uint32_t ChunkBytes = 0x100000u;
    for (uint32_t Lo = HeapBase; Lo < HeapEnd; Lo += ChunkBytes) {
        const uint32_t Hi = (HeapEnd - Lo < ChunkBytes) ? HeapEnd : (Lo + ChunkBytes);
        if (Host && Host->memory_accessible && !Host->memory_accessible(Mem, Lo, Hi - Lo)) continue;
        Visitor(Lo, Hi);
    }
#endif
}

} // namespace SplatPortEngine::Mods::CinemaCamera
