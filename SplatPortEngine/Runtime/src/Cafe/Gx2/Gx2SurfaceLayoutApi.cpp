#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"

#include <algorithm>
#include <cstdlib>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

namespace SurfOff = Renderer::Gx2::SurfaceOffset;
namespace CbOff = Renderer::Gx2::ColorBufferOffset;
namespace DbOff = Renderer::Gx2::DepthBufferOffset;

static void GX2CalcSurfaceSizeAndAlignment(CPUState* Cpu) {
    const uint32_t Surf = Arg(Cpu, 0);
    if (!Surf || !MemoryAccessible(Cpu->mem, Surf, SurfOff::SizeOf)) return;
    auto R = [&](uint32_t Off) { return Read32(Cpu->mem, Surf + Off); };
    const Renderer::Gx2::SurfaceDesc Desc{
        R(SurfOff::Dim),    R(SurfOff::Width), R(SurfOff::Height), R(SurfOff::Depth),    R(SurfOff::MipLevels),
        R(SurfOff::Format), R(SurfOff::Aa),    R(SurfOff::Use),    R(SurfOff::TileMode), R(SurfOff::Swizzle)};
    Renderer::Gx2::SurfaceLayout Resolved;
    if (const auto Layout = Renderer::Gx2::CalcSurfaceLayout(Desc)) {
        Resolved = *Layout;
    } else if (Desc.Format == 0u) {
        Utils::TraceLog(Utils::LogLevel::Warning, "gx2",
                        "Uninitialized surface in GX2CalcSurfaceSizeAndAlignment dim=%u fmt=%X tile=%u aa=%u", Desc.Dim,
                        Desc.Format, Desc.TileMode, Desc.Aa);
        Resolved.Levels = Desc.Levels ? Desc.Levels : 1u;
        Resolved.TileMode = Desc.TileMode;
        Resolved.Swizzle = Desc.Swizzle;
        Resolved.Alignment = 1u;
    } else {
        Utils::TraceLog(Utils::LogLevel::Fatal, "gx2", "Unsupported surface layout dim=%u fmt=%X tile=%u aa=%u",
                        Desc.Dim, Desc.Format, Desc.TileMode, Desc.Aa);
        std::abort();
    }
    Write32(Cpu->mem, Surf + SurfOff::MipLevels, Resolved.Levels);
    Write32(Cpu->mem, Surf + SurfOff::ImageSize, Resolved.ImageSize);
    Write32(Cpu->mem, Surf + SurfOff::MipmapSize, Resolved.MipSize);
    Write32(Cpu->mem, Surf + SurfOff::TileMode, Resolved.TileMode);
    Write32(Cpu->mem, Surf + SurfOff::Swizzle, Resolved.Swizzle);
    Write32(Cpu->mem, Surf + SurfOff::Alignment, Resolved.Alignment);
    Write32(Cpu->mem, Surf + SurfOff::Pitch, Resolved.Pitch);
    for (uint32_t I = 0; I < Resolved.MipOffsets.size(); ++I) {
        Write32(Cpu->mem, Surf + SurfOff::MipOffsets + I * 4u, Resolved.MipOffsets[I]);
    }
}

static void GX2CalcColorBufferAuxInfo(CPUState* Cpu) {
    if (Arg(Cpu, 0) && MemoryAccessible(Cpu->mem, Arg(Cpu, 0), CbOff::SizeOf)) {
        Write32(Cpu->mem, Arg(Cpu, 0) + CbOff::AaSize, 0u);
    }
    if (Arg(Cpu, 1) && MemoryAccessible(Cpu->mem, Arg(Cpu, 1), 4u)) Write32(Cpu->mem, Arg(Cpu, 1), 0u);
    if (Arg(Cpu, 2) && MemoryAccessible(Cpu->mem, Arg(Cpu, 2), 4u)) Write32(Cpu->mem, Arg(Cpu, 2), 256u);
}

static void GX2CalcDepthBufferHiZInfo(CPUState* Cpu) {
    if (Arg(Cpu, 0) && MemoryAccessible(Cpu->mem, Arg(Cpu, 0), DbOff::SizeOf)) {
        Write32(Cpu->mem, Arg(Cpu, 0) + DbOff::HizSize, 0u);
    }
    if (Arg(Cpu, 1) && MemoryAccessible(Cpu->mem, Arg(Cpu, 1), 4u)) Write32(Cpu->mem, Arg(Cpu, 1), 0u);
    if (Arg(Cpu, 2) && MemoryAccessible(Cpu->mem, Arg(Cpu, 2), 4u)) Write32(Cpu->mem, Arg(Cpu, 2), 2048u);
}

static std::optional<Renderer::Gx2::SurfaceLayout> BufferRegisterLayout(CPUState* Cpu, uint32_t Bytes) {
    const uint32_t Addr = Arg(Cpu, 0);
    if (!Addr || !MemoryAccessible(Cpu->mem, Addr, Bytes)) return {};
    auto W = [&](uint32_t O) { return Read32(Cpu->mem, Addr + O); };
    return Renderer::Gx2::CalcSurfaceLayout(
        {W(0), W(4), W(8), W(12), std::max(W(16), W(0x74) + 1u), W(20), W(24), W(28), W(48), W(52)});
}

static void GX2InitColorBufferRegs(CPUState* Cpu) {
    const auto Layout = BufferRegisterLayout(Cpu, CbOff::SizeOf);
    if (!Layout) return;
    const uint32_t Addr = Arg(Cpu, 0);
    auto W = [&](uint32_t O) { return Read32(Cpu->mem, Addr + O); };
    const uint32_t Mip = W(0x74u);
    if (Mip >= Layout->Levels) return;
    const uint32_t Pitch = Layout->LevelPitch[Mip], Height = Layout->LevelHeight[Mip], Format = W(0x14u),
                   Hw = Format & 63u;
    const uint32_t Size = (((Pitch >> 3) - 1u) & 1023u) | ((((Pitch * Height >> 6) - 1u) & 0xFFFFFu) << 10);
    unsigned Number = 0;
    switch (Format & 0xF00u) {
    case 0x100u: Number = 4u; break;
    case 0x200u: Number = 1u; break;
    case 0x300u: Number = 5u; break;
    case 0x400u: Number = 6u; break;
    case 0x800u: Number = 7u; break;
    }
    bool Normalized = false;
    for (unsigned F : {0u,  1u,  2u,  3u,  4u,  6u,  7u,  8u,  9u,  10u, 11u, 12u, 16u, 21u, 22u,
                       23u, 24u, 25u, 26u, 27u, 32u, 36u, 37u, 38u, 44u, 49u, 50u, 51u, 52u, 53u}) {
        Normalized |= (Hw == F);
    }
    const bool Bypass = (Format & 0x100u) || Format == 0x11u || Format == 0x811u || Format == 0x81Cu;
    uint32_t Info = (Hw << 2) | ((Layout->LevelTile[Mip] & 15u) << 8) | (Number << 12) |
                    ((Hw == 12u || Hw == 27u) ? 0x20000u : 0u) | (W(0x18u) ? 0x80000u : 0u);
    if (Bypass)
        Info |= 0x400000u;
    else if (Number == 0u || Number == 1u || Number == 6u)
        Info |= 0x100000u;
    if (!(Format & 0x100u) && Normalized) Info |= 0x8000000u;
    if (Format & 0x800u) Info |= 0x2000000u;
    Write32(Cpu->mem, Addr + 0x88u, Size);
    Write32(Cpu->mem, Addr + 0x8Cu, Info);
    Write32(Cpu->mem, Addr + 0x90u,
            W(0x30u) == 16u ? 0u : ((W(0x78u) & 0x7FFu) | (((W(0x78u) + W(0x7Cu) - 1u) & 0x7FFu) << 13)));
    Write32(Cpu->mem, Addr + 0x94u, 0u);
}

static void GX2InitDepthBufferRegs(CPUState* Cpu) {
    const auto Layout = BufferRegisterLayout(Cpu, DbOff::SizeOf);
    if (!Layout) return;
    const uint32_t Addr = Arg(Cpu, 0);
    auto W = [&](uint32_t O) { return Read32(Cpu->mem, Addr + O); };
    const uint32_t Mip = W(0x74u);
    if (Mip >= Layout->Levels) return;
    const uint32_t Pitch = Layout->LevelPitch[Mip], Height = Layout->LevelHeight[Mip];
    uint32_t Format = 0, Poly = 0;
    switch (W(0x14u)) {
    case 5u:
        Format = 1u;
        Poly = 0xF0u;
        break;
    case 0x11u:
        Format = 3u;
        Poly = 0xE8u;
        break;
    case 0x80Eu:
        Format = 6u;
        Poly = 0x1E9u;
        break;
    case 0x811u:
        Format = 5u;
        Poly = 0x1ECu;
        break;
    case 0x81Cu:
        Format = 7u;
        Poly = 0x1E9u;
        break;
    }
    const uint32_t Values[] = {(((Pitch >> 3) - 1u) & 1023u) | ((((Pitch >> 3) * (Height >> 3) - 1u) & 0xFFFFFu) << 10),
                               (W(0x78u) & 0x7FFu) | (((W(0x78u) + W(0x7Cu) - 1u) & 0x7FFu) << 13),
                               8u | Format | ((Layout->LevelTile[Mip] & 15u) << 15) | (W(0x80u) ? 0x02000000u : 0u),
                               0xBu,
                               ((W(8u) >> 3) - 1u) & 1023u,
                               (((W(4u) >> 5) & 255u) | ((W(8u) << 3) & 0xFF00u)) << 16,
                               Poly};
    for (unsigned I = 0; I < 7u; ++I) Write32(Cpu->mem, Addr + 0x90u + I * 4u, Values[I]);
}

static void GX2InitDepthBufferHiZEnable(CPUState* Cpu) {
    if (Arg(Cpu, 0) && MemoryAccessible(Cpu->mem, Arg(Cpu, 0), DbOff::SizeOf)) {
        Write32(Cpu->mem, Arg(Cpu, 0) + 0x98u,
                (Read32(Cpu->mem, Arg(Cpu, 0) + 0x98u) & 0xFDFFFFFFu) | (Arg(Cpu, 1) == 1u ? 0x02000000u : 0u));
    }
}

void RegisterSurfaceLayout(CPUState* Cpu) {
#define GX2_NONE(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, false, false, true, false>)
#ifdef ADDR_GX2CalcSurfaceSizeAndAlignment
    GX2_NONE(GX2CalcSurfaceSizeAndAlignment);
#endif
#ifdef ADDR_GX2CalcColorBufferAuxInfo
    GX2_NONE(GX2CalcColorBufferAuxInfo);
#endif
#ifdef ADDR_GX2CalcDepthBufferHiZInfo
    GX2_NONE(GX2CalcDepthBufferHiZInfo);
#endif
#ifdef ADDR_GX2InitColorBufferRegs
    GX2_NONE(GX2InitColorBufferRegs);
#endif
#ifdef ADDR_GX2InitDepthBufferRegs
    GX2_NONE(GX2InitDepthBufferRegs);
#endif
#ifdef ADDR_GX2InitDepthBufferHiZEnable
    GX2_NONE(GX2InitDepthBufferHiZEnable);
#endif
#undef GX2_NONE
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
