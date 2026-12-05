#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Gx2/RenderApi.hpp"

#include <algorithm>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static void GX2SetDepthOnlyControl(CPUState* Cpu) {
    Renderer::Gx2::SetDepthStencilControl(Arg(Cpu, 0) != 0, Arg(Cpu, 1) != 0, Arg(Cpu, 2));
}

static void GX2SetAlphaToMask(CPUState* Cpu) {
    constexpr uint32_t Patterns[] = {0xAA00u, 0x17800u, 0x1C600u, 0x12D00u, 0x19300u};
    const uint32_t Val = Patterns[Arg(Cpu, 1) <= 4u ? Arg(Cpu, 1) : 0u] | (Arg(Cpu, 0) & 1u);
    if (DisplayListRecording()) {
        DisplayListRecordRegWrite(Cpu, 0xA351u, Val);
        return;
    }
    const Renderer::Gx2::RegisterWrite W{0xA351u, Val};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}

static void GX2SetStencilMask(CPUState* Cpu) {
    const uint32_t W[] = {((Arg(Cpu, 0) & 255u) << 8) | ((Arg(Cpu, 1) & 255u) << 16) | (Arg(Cpu, 2) & 255u),
                          ((Arg(Cpu, 3) & 255u) << 8) | ((Arg(Cpu, 4) & 255u) << 16) | (Arg(Cpu, 5) & 255u)};
    ApplyRegisterWords(0xA10Cu, W, 2u);
}
static void ApplyStencilMask(CPUState* Cpu, const uint8_t* D) {
    ApplyDescriptorRegisters(Cpu, D, 0xA10Cu, 2u);
}
static void GX2SetStencilMaskReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyStencilMask, 8u);
}

static void ApplyPolygonOffset(CPUState* Cpu, const uint8_t* Desc) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 20u);
    if (!D) return;
    const Renderer::Gx2::RegisterWrite W[] = {{0xA380u, ReadBeWord(D)},
                                              {0xA381u, ReadBeWord(D + 4u)},
                                              {0xA382u, ReadBeWord(D + 8u)},
                                              {0xA383u, ReadBeWord(D + 12u)},
                                              {0xA37Fu, ReadBeWord(D + 16u)}};
    Renderer::Gx2::ApplyRegisters(W, 5u);
}
static void GX2SetPolygonOffsetReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyPolygonOffset, 20u);
}

static void GX2SetPointSize(CPUState* Cpu) {
    auto Fixed = [](double V) { return std::min(FloatToU32Sat(static_cast<float>(V * 8.0)), 0xFFFFu); };
    const Renderer::Gx2::RegisterWrite W{0xA280u, (Fixed(Cpu->f[1]) << 16) | Fixed(Cpu->f[2])};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}

static void GX2SetPolygonControl(CPUState* Cpu) {
    const uint32_t Val = 0x280000u | (Arg(Cpu, 1) & 1u) | ((Arg(Cpu, 2) & 1u) << 1) | ((Arg(Cpu, 0) & 1u) << 2) |
                         ((Arg(Cpu, 3) & 3u) << 3) | ((Arg(Cpu, 4) & 7u) << 5) | ((Arg(Cpu, 5) & 7u) << 8) |
                         ((Arg(Cpu, 6) & 1u) << 11) | ((Arg(Cpu, 7) & 1u) << 12) | ((Gx2Arg(Cpu, 8) & 1u) << 13);
    if (DisplayListRecording()) {
        DisplayListRecordRegWrite(Cpu, 0xA205u, Val);
        return;
    }
    const Renderer::Gx2::RegisterWrite W{0xA205u, Val};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}

static void ApplyPolyCtrl(CPUState* Cpu, const uint8_t* Desc) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 4u);
    if (!D) return;
    const Renderer::Gx2::RegisterWrite W{0xA205u, ReadBeWord(D)};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}
static void GX2SetPolygonControlReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyPolyCtrl, 4u);
}

static void GX2SetRasterizerClipControl(CPUState* Cpu) {
    const uint32_t Val = (1u << 24) | ((Arg(Cpu, 0) & 1u) ? 0u : (1u << 22)) | ((Arg(Cpu, 1) & 1u) ? 0u : (3u << 26));
    if (DisplayListRecording()) {
        DisplayListRecordRegWrite(Cpu, 0xA204u, Val);
        return;
    }
    const Renderer::Gx2::RegisterWrite W{0xA204u, Val};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}
static void GX2SetSpecialState(CPUState* Cpu) {
    Renderer::Gx2::SetSpecialState(Arg(Cpu, 0), (Arg(Cpu, 1) & 1u) != 0);
}
static void GX2SetCullOnlyControl(CPUState* Cpu) {
    const uint32_t Val = 0x280000u | (Arg(Cpu, 1) & 1u) | ((Arg(Cpu, 2) & 1u) << 1) | ((Arg(Cpu, 0) & 1u) << 2);
    if (DisplayListRecording()) {
        DisplayListRecordRegWrite(Cpu, 0xA205u, Val);
        return;
    }
    const Renderer::Gx2::RegisterWrite W{0xA205u, Val};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}
static void GX2SetScissor(CPUState* Cpu) {
    Renderer::Gx2::SetScissor(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), Arg(Cpu, 3));
}
static void GX2SetViewport(CPUState* Cpu) {
    Renderer::Gx2::SetViewport(static_cast<float>(Cpu->f[1]), static_cast<float>(Cpu->f[2]),
                               static_cast<float>(Cpu->f[3]), static_cast<float>(Cpu->f[4]),
                               static_cast<float>(Cpu->f[5]), static_cast<float>(Cpu->f[6]));
}

static void ApplyDepthCtrl(CPUState* Cpu, const uint8_t* Desc) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 4u);
    if (!D) return;
    const Renderer::Gx2::RegisterWrite W{0xA200u, ReadBeWord(D)};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}
static void GX2SetDepthStencilControlReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyDepthCtrl, 4u);
}
static void GX2SetDepthStencilControl(CPUState* Cpu) {
    uint32_t A[13]{};
    for (unsigned I = 0; I < 13u; ++I) A[I] = Gx2Arg(Cpu, I);
    const uint32_t Val = (A[3] & 1u) | ((A[0] & 1u) << 1) | ((A[1] & 1u) << 2) | ((A[2] & 7u) << 4) |
                         ((A[4] & 1u) << 7) | ((A[5] & 7u) << 8) | ((A[8] & 7u) << 11) | ((A[6] & 7u) << 14) |
                         ((A[7] & 7u) << 17) | ((A[9] & 7u) << 20) | ((A[12] & 7u) << 23) | ((A[10] & 7u) << 26) |
                         ((A[11] & 7u) << 29);
    if (DisplayListRecording()) {
        DisplayListRecordRegWrite(Cpu, 0xA200u, Val);
        return;
    }
    const Renderer::Gx2::RegisterWrite W{0xA200u, Val};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}

void RegisterStateMasks(CPUState* Cpu) {
#ifdef ADDR_GX2SetDepthOnlyControl
    OsRegister(Cpu, ADDR_GX2SetDepthOnlyControl, Gx2Call<GX2SetDepthOnlyControl, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetAlphaToMask
    OsRegister(Cpu, ADDR_GX2SetAlphaToMask, Gx2Call<GX2SetAlphaToMask, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetStencilMask
    OsRegister(Cpu, ADDR_GX2SetStencilMask, Gx2Call<GX2SetStencilMask, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetStencilMaskReg
    OsRegister(Cpu, ADDR_GX2SetStencilMaskReg, Gx2Call<GX2SetStencilMaskReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetPolygonControl
    OsRegister(Cpu, ADDR_GX2SetPolygonControl, Gx2Call<GX2SetPolygonControl, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetCullOnlyControl
    OsRegister(Cpu, ADDR_GX2SetCullOnlyControl, Gx2Call<GX2SetCullOnlyControl, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetRasterizerClipControl
    OsRegister(Cpu, ADDR_GX2SetRasterizerClipControl, Gx2Call<GX2SetRasterizerClipControl, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetSpecialState
    OsRegister(Cpu, ADDR_GX2SetSpecialState, Gx2Call<GX2SetSpecialState, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetPointSize
    OsRegister(Cpu, ADDR_GX2SetPointSize, Gx2Call<GX2SetPointSize, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetScissor
    OsRegister(Cpu, ADDR_GX2SetScissor, Gx2Call<GX2SetScissor, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetViewport
    OsRegister(Cpu, ADDR_GX2SetViewport, Gx2Call<GX2SetViewport, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetDepthStencilControl
    OsRegister(Cpu, ADDR_GX2SetDepthStencilControl, Gx2Call<GX2SetDepthStencilControl, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetDepthStencilControlReg
    OsRegister(Cpu, ADDR_GX2SetDepthStencilControlReg,
               Gx2Call<GX2SetDepthStencilControlReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetPolygonControlReg
    OsRegister(Cpu, ADDR_GX2SetPolygonControlReg, Gx2Call<GX2SetPolygonControlReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetPolygonOffsetReg
    OsRegister(Cpu, ADDR_GX2SetPolygonOffsetReg, Gx2Call<GX2SetPolygonOffsetReg, false, true, false, false>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
