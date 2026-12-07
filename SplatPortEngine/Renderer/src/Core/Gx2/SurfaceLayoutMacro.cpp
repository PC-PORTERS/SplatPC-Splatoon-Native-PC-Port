#include "Core/Gx2/SurfaceLayoutDetail.hpp"

#include <algorithm>
#include <bit>

namespace SplatPortEngine::Renderer::Gx2::Detail {

uint32_t NextPow2Value(uint32_t Value) {
    return std::bit_ceil(std::max(Value, 1u));
}

uint64_t AlignUpValue(uint64_t Value, uint32_t Align) {
    return std::has_single_bit(Align) ? (Value + Align - 1u) & ~uint64_t(Align - 1u)
                                      : (Value + Align - 1u) / Align * Align;
}

uint32_t TileThickness(uint32_t Tile) {
    return (Tile == TileTiled1DThick || Tile == TileTiled2DThick) ? 4u : 1u;
}

void PadDimensions(uint32_t Tile, uint32_t PadDims, bool Cube, uint64_t& Pitch, uint32_t PitchAlign, uint64_t& Height,
                   uint32_t HeightAlign, uint64_t& Slices, uint32_t SliceAlign) {
    if (PadDims == 0u) PadDims = 3u;
    Pitch = AlignUpValue(Pitch, PitchAlign);
    if (PadDims > 1u) Height = AlignUpValue(Height, HeightAlign);
    if (PadDims > 2u || TileThickness(Tile) > 1u) {
        if (Cube) Slices = NextPow2Value(static_cast<uint32_t>(Slices));
        if (TileThickness(Tile) > 1u) Slices = AlignUpValue(Slices, SliceAlign);
    }
}

void PadMipLevel(uint32_t Level, bool Cube, uint64_t& Pitch, uint64_t& Height, uint64_t& Slices, uint32_t& PadDims) {
    if (Level == 0u) return;
    Pitch = NextPow2Value(static_cast<uint32_t>(Pitch));
    Height = NextPow2Value(static_cast<uint32_t>(Height));
    if (Cube)
        PadDims = Slices <= 1u ? 2u : 0u;
    else
        Slices = NextPow2Value(static_cast<uint32_t>(Slices));
}

LayoutLevel ComputeMicroLevel(uint32_t Tile, uint32_t Bpp, uint32_t Pitch, uint32_t Height, uint32_t Slices,
                              uint32_t Level, uint32_t PadDims, LevelFlags Flags) {
    LayoutLevel Out;
    uint64_t P = Pitch;
    uint64_t H = Height;
    uint64_t S = Slices;
    PadMipLevel(Level, Flags.Cube, P, H, S, PadDims);
    if (Level > 0u && Tile == TileTiled1DThick && S < 4u) Tile = TileTiled1DThin1;
    Out.BaseAlign = PipeInterleave;
    Out.PitchAlign = std::max(8u, PipeInterleave / Bpp / TileThickness(Tile));
    Out.HeightAlign = 8u;
    if (Flags.Display) Out.PitchAlign = static_cast<uint32_t>(AlignUpValue(Out.PitchAlign, 32u));
    PadDimensions(Tile, PadDims, Flags.Cube, P, Out.PitchAlign, H, Out.HeightAlign, S, TileThickness(Tile));
    Out.Pitch = static_cast<uint32_t>(P);
    Out.Height = static_cast<uint32_t>(H);
    Out.Depth = static_cast<uint32_t>(S);
    Out.Size = (H * P * S * Bpp + 7u) / 8u;
    Out.HwTile = Tile;
    return Out;
}

static void MacroAlignments(uint32_t Tile, uint32_t Bpp, uint32_t& Base, uint32_t& PitchAlign, uint32_t& HeightAlign) {
    const uint32_t Aspect = Tile == TileTiled2DThin2 ? 2u : Tile == TileTiled2DThin4 ? 4u : 1u;
    const uint32_t Thick = TileThickness(Tile);
    const uint32_t MacroW = 8u * LatteBanks / Aspect;
    const uint32_t MacroH = Aspect * 8u * LattePipes;
    PitchAlign = std::max(MacroW, MacroW * (PipeInterleave / Bpp / (8u * Thick)));
    HeightAlign = MacroH;
    const uint32_t MacroBytes = (Bpp * MacroH * MacroW + 7u) >> 3;
    Base = Thick == 1u ? std::max(MacroBytes, (HeightAlign * Bpp * PitchAlign + 7u) >> 3)
                       : std::max(PipeInterleave, (4u * HeightAlign * Bpp * PitchAlign + 7u) >> 3);
    const uint32_t MicroBytes = (Thick * (Bpp << 6) + 7u) >> 3;
    Base /= MicroBytes < SplitSize ? 1u : MicroBytes / SplitSize;
}

LayoutLevel ComputeMacroLevel(uint32_t Tile, uint32_t BaseTile, uint32_t Bpp, uint32_t Pitch, uint32_t Height,
                              uint32_t Slices, uint32_t Level, uint32_t PadDims, LevelFlags Flags) {
    uint64_t P = Pitch;
    uint64_t H = Height;
    uint64_t S = Slices;
    uint32_t HwTile = Tile;
    uint32_t SliceAlign = TileThickness(Tile);
    if (Level > 0u) {
        P = NextPow2Value(Pitch);
        H = NextPow2Value(Height);
        S = NextPow2Value(Slices);
        if (Flags.Cube) {
            S = Slices;
            PadDims = Slices <= 1u ? 2u : 0u;
        }
        if (HwTile == TileTiled2DThick && S < 4u) {
            HwTile = TileTiled2DThin1;
            SliceAlign = 1u;
        }
    }
    LayoutLevel Out;
    const uint32_t PitchFactor = std::max((PipeInterleave >> 3) / Bpp, 1u);
    if (Tile != BaseTile && Level > 0u && BaseTile == TileTiled2DThick && Tile != TileTiled2DThick) {
        MacroAlignments(BaseTile, Bpp, Out.BaseAlign, Out.PitchAlign, Out.HeightAlign);
        if (P < uint64_t(Out.PitchAlign) * PitchFactor || H < Out.HeightAlign) {
            return ComputeMicroLevel(TileTiled1DThin1, Bpp, Pitch, Height, Slices, Level, PadDims, Flags);
        }
    }
    MacroAlignments(Tile, Bpp, Out.BaseAlign, Out.PitchAlign, Out.HeightAlign);
    PadDimensions(Tile, PadDims, Flags.Cube, P, Out.PitchAlign, H, Out.HeightAlign, S, SliceAlign);
    Out.Pitch = static_cast<uint32_t>(P);
    Out.Height = static_cast<uint32_t>(H);
    Out.Depth = static_cast<uint32_t>(S);
    Out.Size = (H * P * S * Bpp + 7u) / 8u;
    Out.HwTile = HwTile;
    return Out;
}

} // namespace SplatPortEngine::Renderer::Gx2::Detail
