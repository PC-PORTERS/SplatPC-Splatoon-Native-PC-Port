#include "Standalone.h"
#include "Gx2/Detile.hpp"
#include "Core/Gx2/DetileBandPool.hpp"
#include "Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

inline constexpr uint64_t ParallelElementsThreshold = 128u * 128u;

bool ValidDesc(const DetileDesc& Desc) {
    return Desc.Width > 0u && Desc.Height > 0u && Desc.Pitch >= Desc.Width && Desc.TileMode <= 16u &&
           (Desc.BitsPerElement == 8u || Desc.BitsPerElement == 16u || Desc.BitsPerElement == 32u ||
            Desc.BitsPerElement == 64u || Desc.BitsPerElement == 128u) &&
           (Desc.SurfaceHeight == 0u || Desc.SurfaceHeight >= Desc.Height);
}

uint32_t ElementAddress(const DetileDesc& Desc, uint32_t X, uint32_t Y) {
    const auto Mode = static_cast<Latte::E_HWTILEMODE>(Desc.TileMode);
    const uint32_t Height = Desc.SurfaceHeight > 0u ? Desc.SurfaceHeight : Desc.Height;
    if (Desc.TileMode <= 1u || Desc.TileMode == 16u) {
        return LatteAddrLib::ComputeSurfaceAddrFromCoordLinear(X, Y, Desc.Slice, 0u, Desc.BitsPerElement, Desc.Pitch,
                                                               Height, 1u);
    }
    if (Desc.TileMode <= 3u) {
        return LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(X, Y, Desc.Slice, Desc.BitsPerElement, Desc.Pitch,
                                                                   Height, Mode, Desc.IsDepth);
    }
    return LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiled(X, Y, Desc.Slice, 0u, Desc.BitsPerElement, Desc.Pitch,
                                                               Height, 1u, Mode, Desc.IsDepth, (Desc.Swizzle >> 8) & 1u,
                                                               (Desc.Swizzle >> 9) & 3u);
}

template <class Fn> bool WithAddresses(const DetileDesc& Desc, Fn&& Transfer) {
    if (Desc.TileMode >= 4u && Desc.TileMode <= 15u && uint64_t(Desc.Width) * Desc.Height >= 512u) {
        LatteAddrLib::CachedSurfaceAddrInfo Info{};
        LatteAddrLib::SetupCachedSurfaceAddrInfo(&Info, Desc.Slice, 0u, Desc.BitsPerElement, Desc.Pitch,
                                                 Desc.SurfaceHeight > 0u ? Desc.SurfaceHeight : Desc.Height, 1u, 1u,
                                                 static_cast<Latte::E_HWTILEMODE>(Desc.TileMode), Desc.IsDepth,
                                                 (Desc.Swizzle >> 8) & 1u, (Desc.Swizzle >> 9) & 3u);
        if (Desc.TileMode == 4u) {
            return Transfer([&](uint32_t X, uint32_t Y) {
                return LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiledCached_tm04_sample1(X, Y, &Info);
            });
        }
        return Transfer([&](uint32_t X, uint32_t Y) {
            return LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiledCached(X, Y, &Info);
        });
    }
    return Transfer([&](uint32_t X, uint32_t Y) { return ElementAddress(Desc, X, Y); });
}

template <size_t Bytes>
bool DetileElements(const DetileDesc& Desc, const uint8_t* Tiled, size_t TiledSize, uint8_t* Out) {
    return WithAddresses(Desc, [&](auto AddressOf) {
        const bool TiledRows = Desc.Width >= 8u && Desc.TileMode >= 4u && Desc.TileMode <= 15u &&
                               uint64_t(Desc.Width) * Desc.Height >= 512u;
        std::array<uint32_t, 64> Offsets{};
        if (TiledRows) {
            const uint32_t Origin = AddressOf(0u, 0u);
            for (unsigned Y = 0u; Y < 8u; ++Y) {
                for (unsigned X = 0u; X < 8u; ++X) Offsets[Y * 8u + X] = AddressOf(X, Y) ^ Origin;
            }
        }
        auto ProcessRows = [&](uint32_t Y0, uint32_t Y1) {
            for (uint32_t Y = Y0; Y < Y1; ++Y) {
                uint32_t X = 0u;
                if (TiledRows) {
                    for (; uint64_t(X) + 8u <= Desc.Width; X += 8u) {
                        const uint32_t Base = AddressOf(X, Y & ~7u);
                        for (unsigned I = 0u; I < 8u; ++I) {
                            const uint32_t Address = Base ^ Offsets[(Y & 7u) * 8u + I];
                            if (uint64_t(Address) + Bytes > TiledSize) return false;
                            std::memcpy(Out + (size_t(Y) * Desc.Width + X + I) * Bytes, Tiled + Address, Bytes);
                        }
                    }
                }
                for (; X < Desc.Width; ++X) {
                    const uint32_t Address = AddressOf(X, Y);
                    if (uint64_t(Address) + Bytes > TiledSize) return false;
                    std::memcpy(Out + (size_t(Y) * Desc.Width + X) * Bytes, Tiled + Address, Bytes);
                }
            }
            return true;
        };
        DetileBandPool& Pool = DetileBandPool::Instance();
        if (Pool.Workers() == 0u || uint64_t(Desc.Width) * Desc.Height < ParallelElementsThreshold ||
            Desc.Height < 2u) {
            return ProcessRows(0u, Desc.Height);
        }
        const unsigned Bands = std::min<unsigned>(Desc.Height, (Pool.Workers() + 1u) * 4u);
        std::atomic<bool> Ok{true};
        Pool.Run(Bands, [&](unsigned Band) {
            const uint32_t Y0 = static_cast<uint32_t>(uint64_t(Desc.Height) * Band / Bands);
            const uint32_t Y1 = static_cast<uint32_t>(uint64_t(Desc.Height) * (Band + 1u) / Bands);
            if (Ok.load(std::memory_order_relaxed) && !ProcessRows(Y0, Y1)) Ok.store(false, std::memory_order_relaxed);
        });
        return Ok.load();
    });
}

template <size_t Bytes>
bool RetileElements(const DetileDesc& Desc, const uint8_t* Linear, uint8_t* Tiled, size_t TiledSize) {
    return WithAddresses(Desc, [&](auto AddressOf) {
        bool BlocksFit = true;
        for (uint64_t Y = 0u; Y < Desc.Height && BlocksFit; Y += 8u) {
            for (uint64_t X = 0u; X < Desc.Width; X += 8u) {
                if (uint64_t(AddressOf(static_cast<uint32_t>(X) | 7u, static_cast<uint32_t>(Y) | 7u)) + Bytes >
                    TiledSize) {
                    BlocksFit = false;
                    break;
                }
            }
        }
        if (!BlocksFit) {
            for (uint32_t Y = 0u; Y < Desc.Height; ++Y) {
                for (uint32_t X = 0u; X < Desc.Width; ++X) {
                    if (uint64_t(AddressOf(X, Y)) + Bytes > TiledSize) return false;
                }
            }
        }
        const bool TiledRows = Desc.Width >= 8u && Desc.TileMode >= 4u && Desc.TileMode <= 15u &&
                               uint64_t(Desc.Width) * Desc.Height >= 512u;
        std::array<uint32_t, 64> Offsets{};
        if (TiledRows) {
            const uint32_t Origin = AddressOf(0u, 0u);
            for (unsigned Y = 0u; Y < 8u; ++Y) {
                for (unsigned X = 0u; X < 8u; ++X) Offsets[Y * 8u + X] = AddressOf(X, Y) ^ Origin;
            }
        }
        for (uint32_t Y = 0u; Y < Desc.Height; ++Y) {
            uint32_t X = 0u;
            if (TiledRows) {
                for (; uint64_t(X) + 8u <= Desc.Width; X += 8u) {
                    const uint32_t Base = AddressOf(X, Y & ~7u);
                    for (unsigned I = 0u; I < 8u; ++I) {
                        std::memcpy(Tiled + (Base ^ Offsets[(Y & 7u) * 8u + I]),
                                    Linear + (size_t(Y) * Desc.Width + X + I) * Bytes, Bytes);
                    }
                }
            }
            for (; X < Desc.Width; ++X) {
                std::memcpy(Tiled + AddressOf(X, Y), Linear + (size_t(Y) * Desc.Width + X) * Bytes, Bytes);
            }
        }
        return true;
    });
}

bool TransferLinearMip0(const DetileDesc& Desc, const uint8_t* Src, uint8_t* Dst, size_t TiledSize, bool ToLinear) {
    const uint32_t Bytes = Desc.BitsPerElement / 8u;
    const uint64_t PitchBytes = uint64_t(Desc.Pitch) * Bytes;
    const uint64_t RowBytes = uint64_t(Desc.Width) * Bytes;
    const uint64_t FirstRow = uint64_t(Desc.Slice) * (Desc.SurfaceHeight > 0u ? Desc.SurfaceHeight : Desc.Height);
    if (RowBytes > TiledSize || FirstRow + Desc.Height - 1u > (TiledSize - RowBytes) / PitchBytes) return false;
    const uint64_t FirstByte = FirstRow * PitchBytes;
    for (uint32_t Y = 0u; Y < Desc.Height; ++Y) {
        if (ToLinear)
            std::memcpy(Dst + size_t(Y) * RowBytes, Src + FirstByte + uint64_t(Y) * PitchBytes, size_t(RowBytes));
        else
            std::memcpy(Dst + FirstByte + uint64_t(Y) * PitchBytes, Src + size_t(Y) * RowBytes, size_t(RowBytes));
    }
    return true;
}

} // namespace Detail

bool DetileMip0(const DetileDesc& Desc, const uint8_t* Tiled, size_t TiledSize, uint8_t* OutLinear) {
    if (!Tiled || !OutLinear || !Detail::ValidDesc(Desc)) return false;
    if (Desc.TileMode <= 1u || Desc.TileMode == 16u) {
        return Detail::TransferLinearMip0(Desc, Tiled, OutLinear, TiledSize, true);
    }
    switch (Desc.BitsPerElement / 8u) {
    case 1: return Detail::DetileElements<1>(Desc, Tiled, TiledSize, OutLinear);
    case 2: return Detail::DetileElements<2>(Desc, Tiled, TiledSize, OutLinear);
    case 4: return Detail::DetileElements<4>(Desc, Tiled, TiledSize, OutLinear);
    case 8: return Detail::DetileElements<8>(Desc, Tiled, TiledSize, OutLinear);
    case 16: return Detail::DetileElements<16>(Desc, Tiled, TiledSize, OutLinear);
    default: return false;
    }
}

bool RetileMip0(const DetileDesc& Desc, const uint8_t* Linear, uint8_t* Tiled, size_t TiledSize) {
    if (!Linear || !Tiled || !Detail::ValidDesc(Desc)) return false;
    if (Desc.TileMode <= 1u || Desc.TileMode == 16u) {
        return Detail::TransferLinearMip0(Desc, Linear, Tiled, TiledSize, false);
    }
    switch (Desc.BitsPerElement / 8u) {
    case 1: return Detail::RetileElements<1>(Desc, Linear, Tiled, TiledSize);
    case 2: return Detail::RetileElements<2>(Desc, Linear, Tiled, TiledSize);
    case 4: return Detail::RetileElements<4>(Desc, Linear, Tiled, TiledSize);
    case 8: return Detail::RetileElements<8>(Desc, Linear, Tiled, TiledSize);
    case 16: return Detail::RetileElements<16>(Desc, Linear, Tiled, TiledSize);
    default: return false;
    }
}

} // namespace SplatPortEngine::Renderer::Gx2
