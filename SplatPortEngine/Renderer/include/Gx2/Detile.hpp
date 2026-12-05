#pragma once

#include <cstddef>
#include <cstdint>

namespace SplatPortEngine::Renderer::Gx2 {

struct DetileDesc {
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Pitch{0};
    uint32_t BitsPerElement{0};
    uint32_t TileMode{0};
    uint32_t Swizzle{0};
    bool IsDepth{false};
    uint32_t Slice{0};
    uint32_t SurfaceHeight{0};
};

// Converts mip 0 of a tiled Latte surface into tightly packed linear elements.
bool DetileMip0(const DetileDesc& Desc, const uint8_t* Tiled, size_t TiledSize, uint8_t* OutLinear);

// Writes tightly packed linear elements back into a tiled Latte mip 0 buffer.
bool RetileMip0(const DetileDesc& Desc, const uint8_t* Linear, uint8_t* Tiled, size_t TiledSize);

} // namespace SplatPortEngine::Renderer::Gx2
