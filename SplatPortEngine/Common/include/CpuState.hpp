#pragma once

// Shared Espresso CPUState and dispatch callback types used by the runtime,
// generated guest code, and standalone native mods.

#include <stdbool.h>
#include <stdint.h>

#ifndef SPLAT_DEFAULT_GUEST_MEMORY_SIZE
#define SPLAT_DEFAULT_GUEST_MEMORY_SIZE 0xFA000000u
#endif

struct CPUState;

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*HostFunc)(struct CPUState* cpu);

#ifdef __cplusplus
}
#endif

typedef struct CPUState {
    uint32_t r[32]; // GPRs
    double f[32];   // FPRs (double precision on Espresso)
    uint32_t cr[8]; // Condition Register fields CR0-CR7 (4 bits each)
    uint32_t lr;    // Link Register
    uint32_t ctr;   // Count Register
    uint32_t xer;   // Integer Exception Register
#ifdef __cplusplus
    uint32_t fpscr{};
#else
    uint32_t fpscr;
#endif

    uint8_t* mem; // Base of the flat guest memory aperture
#ifdef __cplusplus
    uint32_t pc{};
    uint32_t guest_memory_size{SPLAT_DEFAULT_GUEST_MEMORY_SIZE};
#else
    uint32_t pc;
    uint32_t guest_memory_size;
#endif

    HostFunc* dispatch_table; // Indexed by guest_addr >> 2
    uint32_t dispatch_size;
    uint32_t dispatch_ret_addr;

    // Local reservation per emulated CPU; versions are shared across the arena.
    uint8_t* reservation_mem;
    uint32_t reservation_addr;
    uint64_t reservation_version;
    bool reservation_valid;

    // Espresso paired singles: f[n] is ps0, ps1[n] is ps1.
#ifdef __cplusplus
    double ps1[32]{};
    uint32_t gqr[8]{};
#else
    double ps1[32];
    uint32_t gqr[8];
#endif
} CPUState;
