#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

namespace SurfOff = Renderer::Gx2::SurfaceOffset;
namespace TexOff = Renderer::Gx2::TextureOffset;

static void GX2InitTextureRegs(CPUState* Cpu) {
    const uint32_t Tex = Arg(Cpu, 0);
    if (!Tex || !MemoryAccessible(Cpu->mem, Tex, TexOff::SizeOf)) return;
    auto Read = [&](uint32_t Off) { return Read32(Cpu->mem, Tex + Off); };
    auto MinOne = [&](uint32_t Off) {
        uint32_t V = Read(Off);
        if (!V) Write32(Cpu->mem, Tex + Off, V = 1u);
        return V;
    };
    const uint32_t Width = MinOne(SurfOff::Width), Height = MinOne(SurfOff::Height), Depth = MinOne(SurfOff::Depth);
    MinOne(SurfOff::MipLevels);
    const uint32_t Levels = MinOne(TexOff::ViewNumMips), Slices = MinOne(TexOff::ViewNumSlices);
    const uint32_t Dim = Read(SurfOff::Dim), Format = Read(SurfOff::Format), HwFormat = Format & 63u;
    uint32_t Pitch = Read(SurfOff::Pitch);
    if (HwFormat >= 0x31u && HwFormat <= 0x35u) Pitch *= 4u;
    const uint32_t PitchUnits = Pitch < 8u ? 1u : (Pitch / 8u);
    const uint32_t DepthField = Dim == static_cast<uint32_t>(Renderer::Gx2::SurfaceDim::TextureCube)
                                    ? (Depth / 6u - 1u)
                                    : ((Dim == 2u || Dim == 4u || Dim == 5u || Dim == 7u) ? (Depth - 1u) : 0u);
    const uint32_t FirstMip = Read(TexOff::ViewMip), FirstSlice = Read(TexOff::ViewFirstSlice);
    const uint32_t Components = Read(TexOff::CompMap);
    uint32_t Words[5]{};
    Words[0] = (Dim & 7u) | ((Read(SurfOff::TileMode) & 15u) << 3) | ((Read(SurfOff::Use) & 4u) ? 0x80u : 0u) |
               (((PitchUnits - 1u) & 0x7FFu) << 8) | (((Width - 1u) & 0x1FFFu) << 19);
    Words[1] = ((Height - 1u) & 0x1FFFu) | ((DepthField & 0x1FFFu) << 13) | (HwFormat << 26);
    Words[2] = ((Format & 0x200u) ? 0x55u : 0u) | ((Format & 0x800u) ? 0x200u : ((Format & 0x100u) ? 0x100u : 0u)) |
               ((Format & 0x400u) ? 0x800u : 0u) | 0x8000u | ((FirstMip & 15u) << 28);
    for (unsigned C = 0; C < 4u; ++C) Words[2] |= ((Components >> (24u - C * 8u)) & 7u) << (16u + C * 3u);
    const uint32_t Aa = Read(SurfOff::Aa);
    Words[3] =
        ((Aa ? Aa : (FirstMip + Levels - 1u)) & 15u) | ((FirstSlice & 0x1FFFu) << 4) |
        (((FirstSlice + Slices - 1u) & 0x1FFFu) << 17) |
        ((Dim == static_cast<uint32_t>(Renderer::Gx2::SurfaceDim::TextureCube) && DepthField) ? 0x40000000u : 0u);
    Words[4] = (Read(TexOff::Regs + 16u) & ~0xC00000FCu) | 0x800000F0u;
    for (unsigned I = 0; I < 5u; ++I) Write32(Cpu->mem, Tex + TexOff::Regs + I * 4u, Words[I]);
}

void ApplyPixelTexture(CPUState* Cpu, const uint8_t* Desc) {
    Renderer::Gx2::UploadTexture(Arg(Cpu, 0), Arg(Cpu, 1), Cpu->mem, Desc);
}
void ApplyVertexTexture(CPUState* Cpu, const uint8_t* Desc) {
    Renderer::Gx2::BindTexture(Arg(Cpu, 0), Arg(Cpu, 1) + 32u, Cpu->mem, Desc);
}
static void ApplyGeometryTexture(CPUState* Cpu, const uint8_t* Desc) {
    Renderer::Gx2::BindTexture(Arg(Cpu, 0), Arg(Cpu, 1) + 64u, Cpu->mem, Desc);
}

static void GX2SetPixelTexture(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyPixelTexture, TexOff::SizeOf);
}
static void GX2SetVertexTexture(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyVertexTexture, TexOff::SizeOf);
}
static void GX2SetGeometryTexture(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyGeometryTexture, TexOff::SizeOf);
}

static void GX2InitSampler(CPUState* Cpu) {
    const uint32_t Smp = Arg(Cpu, 0);
    if (!Smp || !MemoryAccessible(Cpu->mem, Smp, 12u)) return;
    const uint32_t Clamp = Arg(Cpu, 1) & 7u, Filter = Arg(Cpu, 2) & 7u;
    Write32(Cpu->mem, Smp, 0x02028000u | (Filter << 12) | (Filter << 9) | (Clamp << 6) | (Clamp << 3) | Clamp);
    Write32(Cpu->mem, Smp + 4u, 0x000FFC00u);
    Write32(Cpu->mem, Smp + 8u, 0x80000000u);
}

static void SetSamplerField(CPUState* Cpu, uint32_t Off, uint32_t Mask, uint32_t Val) {
    const uint32_t Smp = Arg(Cpu, 0);
    if (Smp && MemoryAccessible(Cpu->mem, Smp, 12u)) {
        Write32(Cpu->mem, Smp + Off, (Read32(Cpu->mem, Smp + Off) & ~Mask) | (Val & Mask));
    }
}
static void GX2InitSamplerBorderType(CPUState* Cpu) {
    SetSamplerField(Cpu, 0u, 0x00C00000u, (Arg(Cpu, 1) & 3u) << 22);
}
static void GX2InitSamplerClamping(CPUState* Cpu) {
    SetSamplerField(Cpu, 0u, 0x1FFu, (Arg(Cpu, 1) & 7u) | ((Arg(Cpu, 2) & 7u) << 3) | ((Arg(Cpu, 3) & 7u) << 6));
}
static void GX2InitSamplerXYFilter(CPUState* Cpu) {
    const uint32_t Mag = Arg(Cpu, 1) + (Arg(Cpu, 3) ? 4u : 0u), Min = Arg(Cpu, 2) + (Arg(Cpu, 3) ? 4u : 0u);
    SetSamplerField(Cpu, 0u, 0x00387E00u, ((Mag & 7u) << 9) | ((Min & 7u) << 12) | ((Arg(Cpu, 3) & 7u) << 19));
}
static void GX2InitSamplerZMFilter(CPUState* Cpu) {
    SetSamplerField(Cpu, 0u, 0x00078000u, ((Arg(Cpu, 1) & 3u) << 15) | ((Arg(Cpu, 2) & 3u) << 17));
}
static void GX2InitSamplerDepthCompare(CPUState* Cpu) {
    SetSamplerField(Cpu, 0u, 0x1C000000u, (Arg(Cpu, 1) & 7u) << 26);
}
static void GX2InitSamplerLOD(CPUState* Cpu) {
    auto Fixed = [](double V) { return FloatToU32Sat(static_cast<float>(V * 64.0)); };
    if (Arg(Cpu, 0) && MemoryAccessible(Cpu->mem, Arg(Cpu, 0), 12u)) {
        Write32(Cpu->mem, Arg(Cpu, 0) + 4u,
                (Fixed(Cpu->f[1]) & 1023u) | ((Fixed(Cpu->f[2]) & 1023u) << 10) | (Fixed(Cpu->f[3]) << 20));
    }
}

static void ApplySamplerStage(CPUState* Cpu, const uint8_t* Desc, uint32_t Stage) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 12u);
    if (!D || Arg(Cpu, 1) >= 18u) return;
    const uint32_t Base = 0xF000u + (Stage * 18u + Arg(Cpu, 1)) * 3u;
    const Renderer::Gx2::RegisterWrite W[] = {
        {Base, ReadBeWord(D)}, {Base + 1u, ReadBeWord(D + 4u)}, {Base + 2u, ReadBeWord(D + 8u)}};
    Renderer::Gx2::ApplyRegisters(W, 3u);
}
void ApplyPixelSampler(CPUState* Cpu, const uint8_t* D) {
    ApplySamplerStage(Cpu, D, 0u);
}
void ApplyVertexSampler(CPUState* Cpu, const uint8_t* D) {
    ApplySamplerStage(Cpu, D, 1u);
}
static void ApplyGeometrySampler(CPUState* Cpu, const uint8_t* D) {
    ApplySamplerStage(Cpu, D, 2u);
}
static void GX2SetPixelSampler(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyPixelSampler, 12u);
}
static void GX2SetVertexSampler(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyVertexSampler, 12u);
}
static void GX2SetGeometrySampler(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyGeometrySampler, 12u);
}

static void SetSamplerBorder(CPUState* Cpu, uint32_t Stage) {
    if (Arg(Cpu, 0) >= 18u) return;
    Renderer::Gx2::RegisterWrite W[4]{};
    for (unsigned I = 0; I < 4u; ++I)
        W[I] = {0xA400u + Stage * 0x80u + Arg(Cpu, 0) * 4u + I, FloatToWord(Cpu->f[I + 1u])};
    Renderer::Gx2::ApplyRegisters(W, 4u);
}
static void GX2SetPixelSamplerBorderColor(CPUState* Cpu) {
    SetSamplerBorder(Cpu, 0u);
}
static void GX2SetVertexSamplerBorderColor(CPUState* Cpu) {
    SetSamplerBorder(Cpu, 1u);
}
static void GX2SetGeometrySamplerBorderColor(CPUState* Cpu) {
    SetSamplerBorder(Cpu, 2u);
}

void RegisterTexturesSamplers(CPUState* Cpu) {
#define GX2_NONE(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, false, false, true, false>)
#define GX2_SELF(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, false, true, false, false>)
#define GX2_CMD(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, true, false, false, false>)
#ifdef ADDR_GX2InitTextureRegs
    GX2_NONE(GX2InitTextureRegs);
#endif
#ifdef ADDR_GX2SetPixelTexture
    GX2_SELF(GX2SetPixelTexture);
#endif
#ifdef ADDR_GX2SetVertexTexture
    GX2_SELF(GX2SetVertexTexture);
#endif
#ifdef ADDR_GX2SetGeometryTexture
    GX2_SELF(GX2SetGeometryTexture);
#endif
#ifdef ADDR_GX2InitSampler
    GX2_NONE(GX2InitSampler);
#endif
#ifdef ADDR_GX2InitSamplerBorderType
    GX2_NONE(GX2InitSamplerBorderType);
#endif
#ifdef ADDR_GX2InitSamplerClamping
    GX2_NONE(GX2InitSamplerClamping);
#endif
#ifdef ADDR_GX2InitSamplerDepthCompare
    GX2_NONE(GX2InitSamplerDepthCompare);
#endif
#ifdef ADDR_GX2InitSamplerLOD
    GX2_NONE(GX2InitSamplerLOD);
#endif
#ifdef ADDR_GX2InitSamplerXYFilter
    GX2_NONE(GX2InitSamplerXYFilter);
#endif
#ifdef ADDR_GX2InitSamplerZMFilter
    GX2_NONE(GX2InitSamplerZMFilter);
#endif
#ifdef ADDR_GX2SetPixelSampler
    GX2_SELF(GX2SetPixelSampler);
#endif
#ifdef ADDR_GX2SetVertexSampler
    GX2_SELF(GX2SetVertexSampler);
#endif
#ifdef ADDR_GX2SetGeometrySampler
    GX2_SELF(GX2SetGeometrySampler);
#endif
#ifdef ADDR_GX2SetPixelSamplerBorderColor
    GX2_CMD(GX2SetPixelSamplerBorderColor);
#endif
#ifdef ADDR_GX2SetVertexSamplerBorderColor
    GX2_CMD(GX2SetVertexSamplerBorderColor);
#endif
#ifdef ADDR_GX2SetGeometrySamplerBorderColor
    GX2_CMD(GX2SetGeometrySamplerBorderColor);
#endif
#undef GX2_NONE
#undef GX2_SELF
#undef GX2_CMD
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
