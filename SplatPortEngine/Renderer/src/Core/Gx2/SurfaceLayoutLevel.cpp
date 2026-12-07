#include "Core/Gx2/SurfaceLayoutDetail.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Gx2::Detail {

inline constexpr uint32_t Dim1D = 0u;
inline constexpr uint32_t Dim2D = 1u;
inline constexpr uint32_t Dim3D = 2u;
inline constexpr uint32_t DimCube = 3u;
inline constexpr uint32_t Dim1DArray = 4u;
inline constexpr uint32_t Dim2DArray = 5u;

static bool IsBcn(uint32_t Hw) {
    return Hw >= 0x31u && Hw <= 0x35u;
}

uint32_t FormatBitsPerElement(uint32_t HwFormat) {
    static constexpr uint8_t Bits[0x40] = {0x00, 0x08, 0x08, 0x00, 0x00, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
                                           0x20, 0x20, 0x20, 0x20, 0x20, 0x00, 0x20, 0x00, 0x00, 0x20, 0x00, 0x00, 0x20,
                                           0x20, 0x20, 0x40, 0x40, 0x40, 0x40, 0x40, 0x00, 0x80, 0x80, 0x00, 0x00, 0x00,
                                           0x10, 0x10, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x80, 0x80,
                                           0x40, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    return HwFormat < 0x40u ? Bits[HwFormat] : 0u;
}

bool MacroTiledMode(uint32_t TileMode) {
    return TileMode >= TileTiled2DThin1 && TileMode <= 15u;
}

static uint32_t MipLevelTileMode(uint32_t Base, uint32_t Bpp, uint32_t Level, uint32_t Width, uint32_t Height,
                                 uint32_t Slices, bool Depth, bool NoRecursion) {
    uint32_t Mode = Base;
    const uint32_t BytesPerSample = ((Bpp << 6) + 7u) >> 3;
    const uint32_t Samples = TileThickness(Base) > 1u ? 4u : 1u;
    uint32_t TileSlices = 1u;
    if (BytesPerSample > 0u && SplitSize / BytesPerSample > 0u) {
        TileSlices = std::max(1u, Samples / (SplitSize / BytesPerSample));
    }
    if (Base == TileTiled1DThick && Depth) Mode = TileTiled1DThin1;
    if (Base == TileTiled2DThick && (TileSlices > 1u || Depth)) Mode = TileTiled2DThin1;
    if (NoRecursion || Level == 0u) return Mode;

    const uint32_t W = NextPow2Value(Width);
    const uint32_t H = NextPow2Value(Height);
    const uint32_t S = NextPow2Value(Slices);
    const uint32_t MicroBytes = (Bpp * (TileThickness(Mode) << 6) + 7u) >> 3;
    const uint32_t WidthFactor = MicroBytes >= PipeInterleave ? 1u : PipeInterleave / MicroBytes;
    uint32_t MacroW = 8u * LatteBanks;
    uint32_t MacroH = 8u * LattePipes;
    if (Mode == TileTiled2DThin2) {
        MacroW >>= 1;
        MacroH *= 2u;
    } else if (Mode == TileTiled2DThin4) {
        MacroW >>= 2;
        MacroH *= 4u;
    }
    if (MacroTiledMode(Mode) && (W < WidthFactor * MacroW || H < MacroH)) {
        Mode = (Mode == TileTiled2DThick) ? TileTiled1DThick : TileTiled1DThin1;
    }
    if (Mode == TileTiled1DThick && S < 4u) Mode = TileTiled1DThin1;
    if (Mode == TileTiled2DThick && S < 4u) Mode = TileTiled2DThin1;
    return MipLevelTileMode(Mode, Bpp, Level, W, H, S, Depth, true);
}

static LayoutLevel ComputeLinearLevel(uint32_t Tile, uint32_t Bpp, uint32_t Pitch, uint32_t Height, uint32_t Slices,
                                      uint32_t Level, uint32_t PadDims, LevelFlags Flags) {
    LayoutLevel Out;
    Out.BaseAlign = Tile == TileLinearAligned ? PipeInterleave : 1u;
    Out.PitchAlign = Tile == TileLinearAligned ? std::max(64u, 8u * PipeInterleave / Bpp) : 1u;
    Out.HeightAlign = 1u;
    if (Flags.Display) Out.PitchAlign = static_cast<uint32_t>(AlignUpValue(Out.PitchAlign, 32u));
    uint64_t P = Pitch;
    uint64_t H = Height;
    uint64_t S = Slices;
    PadMipLevel(Level, Flags.Cube, P, H, S, PadDims);
    PadDimensions(Tile, PadDims, Flags.Cube, P, Out.PitchAlign, H, Out.HeightAlign, S, 1u);
    Out.Pitch = static_cast<uint32_t>(P);
    Out.Height = static_cast<uint32_t>(H);
    Out.Depth = static_cast<uint32_t>(S);
    Out.Size = (H * P * S * Bpp + 7u) / 8u;
    Out.HwTile = Tile;
    return Out;
}

std::optional<LayoutLevel> ComputeLevelInfo(const SurfaceDesc& Desc, uint32_t Tile, uint32_t Level) {
    const uint32_t Hw = Desc.Format & 0x3Fu;
    const uint32_t Bpp = FormatBitsPerElement(Hw);
    if (Bpp == 0u) return std::nullopt;
    if (Tile == TileLinearSpecial) {
        const uint32_t Block = IsBcn(Hw) ? 4u : 1u;
        LayoutLevel Out;
        Out.Pitch = std::max(1u, ((Desc.Width >> Level) + Block - 1u) / Block);
        uint32_t H = 1u;
        uint32_t S = 1u;
        if (Desc.Dim == Dim2D || Desc.Dim == Dim3D || Desc.Dim == DimCube || Desc.Dim == Dim2DArray)
            H = std::max(Desc.Height >> Level, 1u);
        if (Desc.Dim == Dim3D) S = std::max(Desc.Depth >> Level, 1u);
        if (Desc.Dim == DimCube) S = std::max(Desc.Depth, 6u);
        if (Desc.Dim == Dim1DArray || Desc.Dim == Dim2DArray) S = Desc.Depth;
        Out.Height = std::max(1u, (H + Block - 1u) / Block);
        Out.Depth = S;
        Out.Size = uint64_t(Bpp) * S * Out.Height * Out.Pitch >> 3;
        Out.BaseAlign = Out.PitchAlign = Out.HeightAlign = 1u;
        Out.HwTile = Tile;
        return Out;
    }

    uint32_t Width = std::max(Desc.Width >> Level, 1u);
    uint32_t Height = 1u;
    uint32_t Slices = 1u;
    const LevelFlags Flags{(Desc.Use & ResDepthFlag) != 0u, (Desc.Use & ResScanFlag) != 0u, Desc.Dim == DimCube};
    switch (Desc.Dim) {
    case Dim1D: break;
    case Dim2D: Height = std::max(Desc.Height >> Level, 1u); break;
    case Dim3D:
        Height = std::max(Desc.Height >> Level, 1u);
        Slices = std::max(Desc.Depth >> Level, 1u);
        break;
    case DimCube:
        Height = std::max(Desc.Height >> Level, 1u);
        Slices = std::max(Desc.Depth, 6u);
        break;
    case Dim1DArray: Slices = Desc.Depth; break;
    case Dim2DArray:
        Height = std::max(Desc.Height >> Level, 1u);
        Slices = Desc.Depth;
        break;
    default: return std::nullopt;
    }

    if (IsBcn(Hw)) {
        Width = Level == 0u ? static_cast<uint32_t>(AlignUpValue(Width, 4u)) : NextPow2Value(Width);
        Height = Level == 0u ? static_cast<uint32_t>(AlignUpValue(Height, 4u)) : NextPow2Value(Height);
        Width = std::max(Width / 4u, 1u);
        Height = std::max(Height / 4u, 1u);
    }

    const uint32_t PadDims = Flags.Cube && Level == 0u ? 2u : 0u;
    const uint32_t Mode = MipLevelTileMode(Tile, Bpp, Level, Width, Height, Slices, Flags.Depth, false);
    if (Mode <= TileLinearAligned) return ComputeLinearLevel(Mode, Bpp, Width, Height, Slices, Level, PadDims, Flags);
    if (Mode <= TileTiled1DThick) return ComputeMicroLevel(Mode, Bpp, Width, Height, Slices, Level, PadDims, Flags);
    return ComputeMacroLevel(Mode, Tile, Bpp, Width, Height, Slices, Level, PadDims, Flags);
}

} // namespace SplatPortEngine::Renderer::Gx2::Detail
