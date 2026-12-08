#pragma once

#include "Core/RuntimeC.h"

#include <cstdint>

namespace SplatPortEngine::Runtime {

using Raw16 = SplatRaw16;
using Raw32 = SplatRaw32;
using Raw64 = SplatRaw64;

inline uint8_t Load8Raw(const uint8_t* Mem, uint32_t Addr) {
    return SplatLoad8Raw(Mem, Addr);
}
inline uint16_t Load16Raw(const uint8_t* Mem, uint32_t Addr) {
    return SplatLoad16Raw(Mem, Addr);
}
inline uint32_t Load32Raw(const uint8_t* Mem, uint32_t Addr) {
    return SplatLoad32Raw(Mem, Addr);
}
inline uint64_t Load64Raw(const uint8_t* Mem, uint32_t Addr) {
    return SplatLoad64Raw(Mem, Addr);
}

inline void Store8Raw(uint8_t* Mem, uint32_t Addr, uint8_t V) {
    SplatStore8Raw(Mem, Addr, V);
}
inline void Store16Raw(uint8_t* Mem, uint32_t Addr, uint16_t V) {
    SplatStore16Raw(Mem, Addr, V);
}
inline void Store32Raw(uint8_t* Mem, uint32_t Addr, uint32_t V) {
    SplatStore32Raw(Mem, Addr, V);
}
inline void Store64Raw(uint8_t* Mem, uint32_t Addr, uint64_t V) {
    SplatStore64Raw(Mem, Addr, V);
}

inline uint16_t Bswap16(uint16_t V) {
    return SplatBswap16(V);
}
inline uint32_t Bswap32(uint32_t V) {
    return SplatBswap32(V);
}
inline uint64_t Bswap64(uint64_t V) {
    return SplatBswap64(V);
}

} // namespace SplatPortEngine::Runtime
