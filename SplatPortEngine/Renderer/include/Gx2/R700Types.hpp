#pragma once

#include <cstdint>

namespace SplatPortEngine::Renderer::Gx2 {

struct R700FetchAttribute {
    uint32_t Semantic{0};
    uint32_t Buffer{0};
    uint32_t Offset{0};
    uint32_t Format{0};
    uint32_t Divisor{0};
    uint32_t Endian{0};
    uint32_t DestinationSelect{0};
    bool PerInstance{false};
};

struct R700UniformEntry {
    bool IsRegister{false};
    uint8_t Bank{0};
    uint32_t Index{0};
    uint32_t MappedIndex{0};
};

struct R700NativeAttribute {
    uint32_t Type{0};
    uint32_t Components{0};
    uint32_t DefaultEndian{0};
};

R700NativeAttribute GetNativeAttribute(uint32_t Gx2Format);

} // namespace SplatPortEngine::Renderer::Gx2
