#include "Core/Gx2/SurfaceLayoutDetail.hpp"

#include <algorithm>
#include <bit>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

static uint32_t MaxMipLevels(uint32_t Resolution) {
    return Resolution > 0u ? 32u - static_cast<uint32_t>(std::countl_zero(Resolution)) : 0u;
}

} // namespace Detail

std::optional<SurfaceLayout> CalcSurfaceLayout(const SurfaceDesc& Desc) {
    const uint32_t TileIn = Desc.TileMode;
    if (Desc.Aa != 0u || Desc.Dim > 5u || Detail::FormatBitsPerElement(Desc.Format & 0x3Fu) == 0u) return std::nullopt;
    if (!(TileIn <= Detail::TileTiled2DThick || TileIn == Detail::TileLinearSpecial)) return std::nullopt;

    SurfaceLayout Out;
    uint32_t Tile = TileIn;
    bool ChangeTile = false;
    if (Tile == Detail::TileLinearGeneral) {
        if (Desc.Dim != 0u || (Desc.Use & Detail::ResDepthFlag) != 0u) {
            Tile = (Desc.Dim != 2u || (Desc.Use & 2u) != 0u) ? Detail::TileTiled2DThin1 : Detail::TileTiled2DThick;
            ChangeTile = true;
        } else {
            Tile = Detail::TileLinearAligned;
        }
    }

    uint32_t LastTile = Tile;
    uint32_t Levels = Desc.Levels > 0u ? Desc.Levels : 1u;
    if (Levels > 1u) {
        uint32_t Limit = std::max(Detail::MaxMipLevels(Desc.Width), Detail::MaxMipLevels(Desc.Height));
        if (Desc.Dim == 2u) Limit = std::max(Limit, Detail::MaxMipLevels(Desc.Depth));
        Levels = std::min(Levels, Limit);
    }
    if (Levels > 14u) return std::nullopt;

    uint32_t Swizzle =
        Detail::MacroTiledMode(Tile) ? (Desc.Swizzle & 0xFF00FFFFu) | 0xD0000u : (Desc.Swizzle & 0xFF00FFFFu);
    uint32_t FirstMip = 0u;
    uint32_t PrevSize = 0u;

    for (uint32_t Level = 0u; Level < Levels; ++Level) {
        auto Info = Detail::ComputeLevelInfo(Desc, Tile, Level);
        if (!Info || Info->Size > UINT32_MAX) return std::nullopt;
        if (Level > 0u) {
            uint64_t Pad = 0u;
            if (Detail::MacroTiledMode(LastTile) && !Detail::MacroTiledMode(Info->HwTile)) {
                Swizzle = (Swizzle & 0xFF00FFFFu) | (Level << 16);
                LastTile = Info->HwTile;
                if (Level > 1u) Pad = Swizzle & 0xFFFFu;
            }
            Pad += (Info->BaseAlign - PrevSize % Info->BaseAlign) % Info->BaseAlign;
            const uint64_t Offset = Pad + PrevSize + (Level > 1u ? Out.MipOffsets[Level - 2u] : 0u);
            if (Offset > UINT32_MAX) return std::nullopt;
            if (Level == 1u)
                FirstMip = static_cast<uint32_t>(Offset);
            else
                Out.MipOffsets[Level - 1u] = static_cast<uint32_t>(Offset);
        } else {
            if (ChangeTile) {
                if (Tile != Info->HwTile) {
                    Tile = Info->HwTile;
                    Info = Detail::ComputeLevelInfo(Desc, Tile, 0u);
                    if (!Info) return std::nullopt;
                    if (!Detail::MacroTiledMode(Tile)) Swizzle &= 0xFF00FFFFu;
                    LastTile = Tile;
                }
                if (Desc.Width < Info->PitchAlign && Desc.Height < Info->HeightAlign) {
                    Tile = (Tile == Detail::TileTiled2DThick) ? Detail::TileTiled1DThick : Detail::TileTiled1DThin1;
                    Info = Detail::ComputeLevelInfo(Desc, Tile, 0u);
                    if (!Info) return std::nullopt;
                    Swizzle &= 0xFF00FFFFu;
                    LastTile = Tile;
                }
            }
            Out.ImageSize = static_cast<uint32_t>(Info->Size);
            Out.Alignment = Info->BaseAlign;
            Out.Pitch = Info->Pitch;
            Out.PaddedHeight = Info->Height;
        }
        PrevSize = static_cast<uint32_t>(Info->Size);
        Out.LevelPitch[Level] = Info->Pitch;
        Out.LevelHeight[Level] = Info->Height;
        Out.LevelTile[Level] = Info->HwTile;
        Out.LevelSize[Level] = static_cast<uint32_t>(Info->Size);
    }

    const uint64_t MipSize = Levels > 1u ? uint64_t(PrevSize) + (Levels > 2u ? Out.MipOffsets[Levels - 2u] : 0u) : 0u;
    if (MipSize > UINT32_MAX) return std::nullopt;
    Out.MipSize = static_cast<uint32_t>(MipSize);
    Out.MipOffsets[0] = FirstMip;
    Out.Levels = Levels;
    Out.TileMode = Tile;
    Out.Swizzle = Swizzle;
    return Out;
}

} // namespace SplatPortEngine::Renderer::Gx2
