#pragma once

#include "Gx2/SurfaceLayout.hpp"

#include <cstdint>
#include <optional>

namespace SplatPortEngine::Renderer::Gx2::Detail {

struct LayoutLevel {
    uint32_t Pitch{0};
    uint32_t Height{0};
    uint32_t Depth{0};
    uint32_t HwTile{0};
    uint32_t BaseAlign{0};
    uint32_t PitchAlign{0};
    uint32_t HeightAlign{0};
    uint64_t Size{0};
};

struct LevelFlags {
    bool Depth{false};
    bool Display{false};
    bool Cube{false};
};

inline constexpr uint32_t LattePipes = 2u;
inline constexpr uint32_t LatteBanks = 4u;
inline constexpr uint32_t PipeInterleave = 256u;
inline constexpr uint32_t SplitSize = 2048u;

inline constexpr uint32_t TileLinearGeneral = 0u;
inline constexpr uint32_t TileLinearAligned = 1u;
inline constexpr uint32_t TileTiled1DThin1 = 2u;
inline constexpr uint32_t TileTiled1DThick = 3u;
inline constexpr uint32_t TileTiled2DThin1 = 4u;
inline constexpr uint32_t TileTiled2DThin2 = 5u;
inline constexpr uint32_t TileTiled2DThin4 = 6u;
inline constexpr uint32_t TileTiled2DThick = 7u;
inline constexpr uint32_t TileLinearSpecial = 16u;
inline constexpr uint32_t ResDepthFlag = 4u;
inline constexpr uint32_t ResScanFlag = 8u;

uint32_t NextPow2Value(uint32_t Value);
uint64_t AlignUpValue(uint64_t Value, uint32_t Align);
uint32_t TileThickness(uint32_t Tile);
void PadDimensions(uint32_t Tile, uint32_t PadDims, bool Cube, uint64_t& Pitch, uint32_t PitchAlign, uint64_t& Height,
                   uint32_t HeightAlign, uint64_t& Slices, uint32_t SliceAlign);
void PadMipLevel(uint32_t Level, bool Cube, uint64_t& Pitch, uint64_t& Height, uint64_t& Slices, uint32_t& PadDims);

LayoutLevel ComputeMicroLevel(uint32_t Tile, uint32_t Bpp, uint32_t Pitch, uint32_t Height, uint32_t Slices,
                              uint32_t Level, uint32_t PadDims, LevelFlags Flags);
LayoutLevel ComputeMacroLevel(uint32_t Tile, uint32_t BaseTile, uint32_t Bpp, uint32_t Pitch, uint32_t Height,
                              uint32_t Slices, uint32_t Level, uint32_t PadDims, LevelFlags Flags);

uint32_t FormatBitsPerElement(uint32_t HwFormat);
bool MacroTiledMode(uint32_t TileMode);
std::optional<LayoutLevel> ComputeLevelInfo(const SurfaceDesc& Desc, uint32_t Tile, uint32_t Level);

} // namespace SplatPortEngine::Renderer::Gx2::Detail
