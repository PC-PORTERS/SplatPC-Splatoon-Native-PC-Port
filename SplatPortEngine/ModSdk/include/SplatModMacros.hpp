#pragma once

#include <stdint.h>
#include <string.h>

// Big-endian guest memory helpers and C++20 trampoline hook macros.
static inline uint8_t splatmod_read8(const uint8_t* mem, uint32_t addr) {
    return mem[addr];
}

static inline uint16_t splatmod_read16(const uint8_t* mem, uint32_t addr) {
    uint8_t b[2];
    memcpy(b, mem + addr, 2);
    return (uint16_t)(((uint16_t)b[0] << 8) | (uint16_t)b[1]);
}

static inline uint32_t splatmod_read32(const uint8_t* mem, uint32_t addr) {
    uint8_t b[4];
    memcpy(b, mem + addr, 4);
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | (uint32_t)b[3];
}

static inline uint64_t splatmod_read64(const uint8_t* mem, uint32_t addr) {
    return ((uint64_t)splatmod_read32(mem, addr) << 32) | (uint64_t)splatmod_read32(mem, addr + 4);
}

static inline float splatmod_read_f32(const uint8_t* mem, uint32_t addr) {
    uint32_t bits = splatmod_read32(mem, addr);
    float value;
    memcpy(&value, &bits, 4);
    return value;
}

static inline void splatmod_write8(uint8_t* mem, uint32_t addr, uint8_t value) {
    mem[addr] = value;
}

static inline void splatmod_write16(uint8_t* mem, uint32_t addr, uint16_t value) {
    uint8_t b[2] = {(uint8_t)(value >> 8), (uint8_t)value};
    memcpy(mem + addr, b, 2);
}

static inline void splatmod_write32(uint8_t* mem, uint32_t addr, uint32_t value) {
    uint8_t b[4] = {(uint8_t)(value >> 24), (uint8_t)(value >> 16), (uint8_t)(value >> 8), (uint8_t)value};
    memcpy(mem + addr, b, 4);
}

static inline void splatmod_write64(uint8_t* mem, uint32_t addr, uint64_t value) {
    splatmod_write32(mem, addr, (uint32_t)(value >> 32));
    splatmod_write32(mem, addr + 4, (uint32_t)value);
}

static inline void splatmod_write_f32(uint8_t* mem, uint32_t addr, float value) {
    uint32_t bits;
    memcpy(&bits, &value, 4);
    splatmod_write32(mem, addr, bits);
}

#ifdef __cplusplus
enum class HookPriority : unsigned int {
    LOW = SPLATMOD_PRIORITY_LOW,
    MEDIUM = SPLATMOD_PRIORITY_MEDIUM,
    HIGH = SPLATMOD_PRIORITY_HIGH,
    ULTRA_HIGH = SPLATMOD_PRIORITY_ULTRA_HIGH,
};

#define SPLAT_DEFINE_GUEST_HOOK(Name)                                                                                  \
    struct Name {                                                                                                      \
        static inline SplatModGuestOrig s_orig = nullptr;                                                              \
        static inline SplatModHookHandle s_handle = 0;                                                                 \
        static inline void Orig(CPUState* cpu) {                                                                       \
            if (s_orig) s_orig(cpu);                                                                                   \
        }                                                                                                              \
        static inline bool InstallAt(const SplatModHost* host, uint32_t guest_addr, unsigned int priority = 0u) {      \
            if (!host || !host->hook_guest || s_handle) return false;                                                  \
            s_handle = host->hook_guest(guest_addr, &Name::Callback, &Name::s_orig, priority);                         \
            return s_handle != 0;                                                                                      \
        }                                                                                                              \
        static inline bool InstallAt(const SplatModHost* host, uint32_t guest_addr, HookPriority priority) {           \
            return InstallAt(host, guest_addr, static_cast<unsigned int>(priority));                                   \
        }                                                                                                              \
        static inline void Uninstall(const SplatModHost* host) {                                                       \
            if (host && host->unhook_guest && s_handle) {                                                              \
                host->unhook_guest(s_handle);                                                                          \
                s_handle = 0;                                                                                          \
                s_orig = nullptr;                                                                                      \
            }                                                                                                          \
        }                                                                                                              \
        static void Callback(CPUState* cpu, uint32_t guest_addr);                                                      \
    };

#define SPLAT_DEFINE_NATIVE_HOOK(Name, Ret, Args)                                                                      \
    struct Name {                                                                                                      \
        using FnType = Ret(*) Args;                                                                                    \
        static inline FnType s_orig = nullptr;                                                                         \
        static inline SplatModHookHandle s_handle = 0;                                                                 \
        template <typename... CallArgs> static inline Ret Orig(CallArgs&&... call_args) {                              \
            return s_orig(static_cast<CallArgs&&>(call_args)...);                                                      \
        }                                                                                                              \
        static inline bool InstallAt(const SplatModHost* host, void* target, unsigned int priority = 0u) {             \
            if (!host || !host->hook_native || s_handle) return false;                                                 \
            void* orig_ptr = nullptr;                                                                                  \
            s_handle = host->hook_native(target, reinterpret_cast<void*>(&Name::Callback), &orig_ptr, priority);       \
            s_orig = reinterpret_cast<FnType>(orig_ptr);                                                               \
            return s_handle != 0;                                                                                      \
        }                                                                                                              \
        static inline bool InstallAt(const SplatModHost* host, void* target, HookPriority priority) {                  \
            return InstallAt(host, target, static_cast<unsigned int>(priority));                                       \
        }                                                                                                              \
        static inline bool InstallAtFn(const SplatModHost* host, FnType target, unsigned int priority = 0u) {          \
            return InstallAt(host, reinterpret_cast<void*>(target), priority);                                         \
        }                                                                                                              \
        static inline bool InstallAtFn(const SplatModHost* host, FnType target, HookPriority priority) {               \
            return InstallAtFn(host, target, static_cast<unsigned int>(priority));                                     \
        }                                                                                                              \
        static inline void Uninstall(const SplatModHost* host) {                                                       \
            if (host && host->unhook_native && s_handle) {                                                             \
                host->unhook_native(s_handle);                                                                         \
                s_handle = 0;                                                                                          \
                s_orig = nullptr;                                                                                      \
            }                                                                                                          \
        }                                                                                                              \
        static Ret Callback Args;                                                                                      \
    };
#endif
