#pragma once

#include <cstdint>

namespace SplatPortEngine::Common::MemoryLayout {

// Loaded image and main stack live below 0x20000000; bootstrap allocator in
// [0x20000000, 0x28000000); 1 GiB MEM2 application heap above it.
inline constexpr uint32_t ApplicationHeapBase = 0x28000000u;
inline constexpr uint32_t ApplicationHeapSize = 0x40000000u;
inline constexpr uint32_t ApplicationArenaEnd = ApplicationHeapBase + ApplicationHeapSize;
static_assert(uint64_t(ApplicationHeapBase) + ApplicationHeapSize == ApplicationArenaEnd);

// Cafe optional OverlayArena virtual mapping.
inline constexpr uint32_t OverlayBase = 0xA0000000u;
inline constexpr uint32_t OverlaySize = 0x1C000000u;
static_assert(ApplicationArenaEnd < OverlayBase);

// Cafe foreground-bucket and MEM1 base heaps.
inline constexpr uint32_t FgFreeBase = 0xE0000000u;
inline constexpr uint32_t FgFreeSize = 0x02800000u;
inline constexpr uint32_t Mem1Base = 0xF4000000u;
inline constexpr uint32_t Mem1Size = 0x02000000u;
static_assert(OverlayBase + OverlaySize <= FgFreeBase);
static_assert(FgFreeBase + FgFreeSize <= Mem1Base);

// Cafe shared-data area (system fonts).
inline constexpr uint32_t SharedDataBase = 0xF8000000u;
inline constexpr uint32_t SharedDataSize = 0x02000000u;
static_assert(Mem1Base + Mem1Size <= SharedDataBase);
inline constexpr uint32_t ArenaEnd = SharedDataBase + SharedDataSize;

// Flat 4 GiB aperture + slop so any guest effective address maps directly.
inline constexpr uint64_t GuestApertureSize = 0x100000000ull + 0x10000ull;
static_assert(ArenaEnd <= 0x100000000ull);

} // namespace SplatPortEngine::Common::MemoryLayout
