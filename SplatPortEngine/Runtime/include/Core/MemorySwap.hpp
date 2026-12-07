#pragma once

#include "Utils.hpp"

#include <cstdint>

namespace SplatPortEngine::Runtime {

#pragma pack(push, 1)
struct Raw16 {
    uint16_t Value;
};
struct Raw32 {
    uint32_t Value;
};
struct Raw64 {
    uint64_t Value;
};
#pragma pack(pop)

inline uint8_t Load8Raw(const uint8_t* Mem, uint32_t Addr) {
    return *reinterpret_cast<const volatile uint8_t*>(Mem + Addr);
}
inline uint16_t Load16Raw(const uint8_t* Mem, uint32_t Addr) {
    return reinterpret_cast<const volatile Raw16*>(Mem + Addr)->Value;
}
inline uint32_t Load32Raw(const uint8_t* Mem, uint32_t Addr) {
    return reinterpret_cast<const volatile Raw32*>(Mem + Addr)->Value;
}
inline uint64_t Load64Raw(const uint8_t* Mem, uint32_t Addr) {
    return reinterpret_cast<const volatile Raw64*>(Mem + Addr)->Value;
}

inline void Store8Raw(uint8_t* Mem, uint32_t Addr, uint8_t V) {
    *reinterpret_cast<volatile uint8_t*>(Mem + Addr) = V;
}
inline void Store16Raw(uint8_t* Mem, uint32_t Addr, uint16_t V) {
    reinterpret_cast<volatile Raw16*>(Mem + Addr)->Value = V;
}
inline void Store32Raw(uint8_t* Mem, uint32_t Addr, uint32_t V) {
    reinterpret_cast<volatile Raw32*>(Mem + Addr)->Value = V;
}
inline void Store64Raw(uint8_t* Mem, uint32_t Addr, uint64_t V) {
    reinterpret_cast<volatile Raw64*>(Mem + Addr)->Value = V;
}

inline uint16_t Bswap16(uint16_t V) {
    return Utils::ByteSwap16(V);
}
inline uint32_t Bswap32(uint32_t V) {
    return Utils::ByteSwap32(V);
}
inline uint64_t Bswap64(uint64_t V) {
    return Utils::ByteSwap64(V);
}

} // namespace SplatPortEngine::Runtime
