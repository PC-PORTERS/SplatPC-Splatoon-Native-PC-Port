#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace SplatPortEngine::Renderer::Gx2 {

struct SurfaceDesc {
    uint32_t Dim{0};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Depth{0};
    uint32_t Levels{0};
    uint32_t Format{0};
    uint32_t Aa{0};
    uint32_t Use{0};
    uint32_t TileMode{0};
    uint32_t Swizzle{0};
};

struct SurfaceLayout {
    uint32_t Levels{0};
    uint32_t ImageSize{0};
    uint32_t MipSize{0};
    uint32_t TileMode{0};
    uint32_t Swizzle{0};
    uint32_t Alignment{0};
    uint32_t Pitch{0};
    std::array<uint32_t, 13> MipOffsets{};
    uint32_t PaddedHeight{0};
    std::array<uint32_t, 14> LevelPitch{};
    std::array<uint32_t, 14> LevelHeight{};
    std::array<uint32_t, 14> LevelTile{};
    std::array<uint32_t, 14> LevelSize{};
};

std::optional<SurfaceLayout> CalcSurfaceLayout(const SurfaceDesc& Desc);

} // namespace SplatPortEngine::Renderer::Gx2
