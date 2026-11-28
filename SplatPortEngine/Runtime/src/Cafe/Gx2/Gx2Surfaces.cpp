#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Hooks/StaffRollPages.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

namespace SurfOff = Renderer::Gx2::SurfaceOffset;
namespace CbOff = Renderer::Gx2::ColorBufferOffset;
namespace DbOff = Renderer::Gx2::DepthBufferOffset;

static void ApplyColorBuffer(CPUState* Cpu, const uint8_t* Desc) {
    Renderer::Gx2::SetColorBuffer(Arg(Cpu, 0), Cpu->mem, Desc, Arg(Cpu, 1));
}
static void ApplyDepthBuffer(CPUState* Cpu, const uint8_t* Desc) {
    Renderer::Gx2::SetDepthBuffer(Arg(Cpu, 0), Cpu->mem, Desc);
}
static void GX2SetColorBuffer(CPUState* Cpu) {
    if (Arg(Cpu, 0) && MemoryAccessible(Cpu->mem, Arg(Cpu, 0) + SurfOff::Format, 4u)) {
        Hooks::StaffRollNoteColorBuffer(Read32(Cpu->mem, Arg(Cpu, 0) + SurfOff::Format));
    }
    DescriptorCommand(Cpu, ApplyColorBuffer, CbOff::SizeOf);
}
static void GX2SetDepthBuffer(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyDepthBuffer, DbOff::SizeOf);
}

static void ApplySurfaceCopy(CPUState* Cpu, const uint8_t* D) {
    Renderer::Gx2::CopySurface(D, Arg(Cpu, 1), Arg(Cpu, 2), D + SurfOff::SizeOf, Arg(Cpu, 4), Arg(Cpu, 5), Cpu->mem);
}
static void ApplyDepthConvert(CPUState* Cpu, const uint8_t* D) {
    std::array<uint8_t, DbOff::SizeOf> Src{};
    std::copy_n(D, Src.size(), Src.data());
    Src[SurfOff::Use + 3u] |= 4u;
    const uint32_t Slices = ReadBeWord(D + DbOff::ViewNumSlices);
    for (unsigned I = 0; I < Slices; ++I) {
        Renderer::Gx2::CopySurface(Src.data(), ReadBeWord(D + DbOff::ViewMip),
                                   ReadBeWord(D + DbOff::ViewFirstSlice) + I, D + DbOff::SizeOf, Arg(Cpu, 2),
                                   Arg(Cpu, 3) + I, Cpu->mem);
    }
}
static void SurfacePairCommand(CPUState* Cpu, DescriptorFn Fn, uint32_t Src, uint32_t SrcBytes, uint32_t Dst) {
    if (!GuestDesc(Cpu, Src, SrcBytes) || !GuestDesc(Cpu, Dst, SurfOff::SizeOf)) return;
    std::vector<uint8_t> Snap(Cpu->mem + Src, Cpu->mem + Src + SrcBytes);
    Snap.insert(Snap.end(), Cpu->mem + Dst, Cpu->mem + Dst + SurfOff::SizeOf);
    const bool CpuCopy = Fn == ApplySurfaceCopy && (ReadBeWord(Cpu->mem + Src + SurfOff::TileMode) == 16u ||
                                                    ReadBeWord(Cpu->mem + Dst + SurfOff::TileMode) == 16u);
    if (CpuCopy ? DisplayListOpen() : DisplayListRecording())
        DisplayListRecordSnapshot(Fn, Cpu, Snap);
    else
        Renderer::Gx2::RunOnRenderThread(true, [&]() { Fn(Cpu, Snap.data()); }, ThreadCoreSlot);
}
static void GX2CopySurface(CPUState* Cpu) {
    SurfacePairCommand(Cpu, ApplySurfaceCopy, Arg(Cpu, 0), SurfOff::SizeOf, Arg(Cpu, 3));
}
static void GX2ConvertDepthBufferToTextureSurface(CPUState* Cpu) {
    SurfacePairCommand(Cpu, ApplyDepthConvert, Arg(Cpu, 0), DbOff::SizeOf, Arg(Cpu, 1));
}
static void GX2ExpandDepthBuffer(CPUState* Cpu) {
    (void)Cpu;
}

static void GX2Invalidate(CPUState* Cpu) {
    if (!(Arg(Cpu, 0) & 0x2u)) return;
    struct InvalidateWork final : Renderer::Gx2::AsyncWork {
        uint32_t Addr, Size;
        InvalidateWork(uint32_t A, uint32_t S) : Addr(A), Size(S) {}
        void Run() override { Renderer::Gx2::InvalidateTextures(Addr, Size); }
    };
    const uint32_t Addr = Arg(Cpu, 1), Size = Arg(Cpu, 2);
    if (Renderer::Gx2::IsAsyncQueueActive())
        Renderer::Gx2::PostAsyncWork(std::make_unique<InvalidateWork>(Addr, Size), ThreadCoreSlot);
    else
        Renderer::Gx2::RunOnRenderThread(
            false, [&]() { Renderer::Gx2::InvalidateTextures(Addr, Size); }, ThreadCoreSlot);
}

void RegisterSurfaces(CPUState* Cpu) {
    RegisterSurfaceLayout(Cpu);
#define GX2_NONE(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, false, false, true, false>)
#define GX2_SELF(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, false, true, false, false>)
#ifdef ADDR_GX2ExpandDepthBuffer
    GX2_NONE(GX2ExpandDepthBuffer);
#endif
#ifdef ADDR_GX2Invalidate
    GX2_NONE(GX2Invalidate);
#endif
#ifdef ADDR_GX2SetColorBuffer
    GX2_SELF(GX2SetColorBuffer);
#endif
#ifdef ADDR_GX2SetDepthBuffer
    GX2_SELF(GX2SetDepthBuffer);
#endif
#ifdef ADDR_GX2CopySurface
    GX2_SELF(GX2CopySurface);
#endif
#ifdef ADDR_GX2ConvertDepthBufferToTextureSurface
    GX2_SELF(GX2ConvertDepthBufferToTextureSurface);
#endif
#undef GX2_NONE
#undef GX2_SELF
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
