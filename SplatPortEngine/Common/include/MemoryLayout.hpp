#pragma once

#include <stdint.h>

// Loaded image and main stack live below 0x20000000; bootstrap allocator in
// [0x20000000, 0x28000000); 1 GiB MEM2 application heap above it.
#define SPLAT_APPLICATION_HEAP_BASE ((uint32_t)0x28000000u)
#define SPLAT_APPLICATION_HEAP_SIZE ((uint32_t)0x40000000u)
#define SPLAT_APPLICATION_ARENA_END ((uint32_t)(SPLAT_APPLICATION_HEAP_BASE + SPLAT_APPLICATION_HEAP_SIZE))

// Cafe optional OverlayArena virtual mapping.
#define SPLAT_OVERLAY_BASE ((uint32_t)0xA0000000u)
#define SPLAT_OVERLAY_SIZE ((uint32_t)0x1C000000u)

// Cafe foreground-bucket and MEM1 base heaps.
#define SPLAT_FG_FREE_BASE ((uint32_t)0xE0000000u)
#define SPLAT_FG_FREE_SIZE ((uint32_t)0x02800000u)
#define SPLAT_MEM1_BASE ((uint32_t)0xF4000000u)
#define SPLAT_MEM1_SIZE ((uint32_t)0x02000000u)

// Cafe shared-data area (system fonts).
#define SPLAT_SHARED_DATA_BASE ((uint32_t)0xF8000000u)
#define SPLAT_SHARED_DATA_SIZE ((uint32_t)0x02000000u)
#define SPLAT_ARENA_END ((uint32_t)(SPLAT_SHARED_DATA_BASE + SPLAT_SHARED_DATA_SIZE))

// Flat 4 GiB aperture + slop so any guest effective address maps directly.
#define SPLAT_GUEST_APERTURE_SIZE ((uint64_t)(0x100000000ull + 0x10000ull))

#ifdef __cplusplus
namespace SplatPortEngine::Common::MemoryLayout {

inline constexpr uint32_t ApplicationHeapBase = SPLAT_APPLICATION_HEAP_BASE;
inline constexpr uint32_t ApplicationHeapSize = SPLAT_APPLICATION_HEAP_SIZE;
inline constexpr uint32_t ApplicationArenaEnd = SPLAT_APPLICATION_ARENA_END;
static_assert(uint64_t(ApplicationHeapBase) + ApplicationHeapSize == ApplicationArenaEnd);

inline constexpr uint32_t OverlayBase = SPLAT_OVERLAY_BASE;
inline constexpr uint32_t OverlaySize = SPLAT_OVERLAY_SIZE;
static_assert(ApplicationArenaEnd < OverlayBase);

inline constexpr uint32_t FgFreeBase = SPLAT_FG_FREE_BASE;
inline constexpr uint32_t FgFreeSize = SPLAT_FG_FREE_SIZE;
inline constexpr uint32_t Mem1Base = SPLAT_MEM1_BASE;
inline constexpr uint32_t Mem1Size = SPLAT_MEM1_SIZE;
static_assert(OverlayBase + OverlaySize <= FgFreeBase);
static_assert(FgFreeBase + FgFreeSize <= Mem1Base);

inline constexpr uint32_t SharedDataBase = SPLAT_SHARED_DATA_BASE;
inline constexpr uint32_t SharedDataSize = SPLAT_SHARED_DATA_SIZE;
static_assert(Mem1Base + Mem1Size <= SharedDataBase);
inline constexpr uint32_t ArenaEnd = SPLAT_ARENA_END;

inline constexpr uint64_t GuestApertureSize = SPLAT_GUEST_APERTURE_SIZE;
static_assert(ArenaEnd <= 0x100000000ull);

} // namespace SplatPortEngine::Common::MemoryLayout
#endif
