#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/BlendState.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"

#include <array>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static Renderer::Gx2::ColorBlendState ColorBlend{};

static void ApplyColorBlend() {
    const auto& B = ColorBlend.Target0;
    Renderer::Gx2::SetBlendControl(ColorBlend.BlendTarget0(), B.SrcColor, B.DstColor, B.ColorCombine, B.SrcAlpha,
                                   B.DstAlpha, B.AlphaCombine);
    Renderer::Gx2::SetColorWrite(ColorBlend.ColorWrite);
}

void ApplyNativeDefaultState(CPUState*) {
    constexpr Renderer::Gx2::RegisterWrite Defaults[] = {
        {0xA200, 0x49749716}, {0xA205, 0x280240},   {0xA10C, 0x00FFFF01}, {0xA10D, 0x00FFFF01},
        {0xA380, 0},          {0xA381, 0},          {0xA382, 0},          {0xA383, 0},
        {0xA37F, 0},          {0xA280, 0x00080008}, {0xA103, 0xFFFFFFFF}, {0xA104, 1},
        {0xA10E, 0},          {0xA351, 0xAA00},     {0xA2AC, 0},          {0xA343, 0},
    };
    Renderer::Gx2::ApplyRegisters(Defaults, std::size(Defaults));
    Renderer::Gx2::SetTargetChannelMasks(0xFFFFFFFFu);
    ColorBlend.SetColorControl(0u, 1u);
    ColorBlend.SetBlendControl(0u, 4u, 5u, 0u, 1u, 4u, 5u, 0u);
    ApplyColorBlend();
}

static void ApplyClearColor(CPUState* Cpu, const uint8_t* Desc) {
    Renderer::Gx2::ClearColorBuffer(Arg(Cpu, 0), Cpu->mem, static_cast<float>(Cpu->f[1]), static_cast<float>(Cpu->f[2]),
                                    static_cast<float>(Cpu->f[3]), static_cast<float>(Cpu->f[4]), Desc);
}
static void GX2ClearColor(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyClearColor, Renderer::Gx2::ColorBufferOffset::SizeOf);
}

static void ApplyClearDepth(CPUState* Cpu, const uint8_t* Desc) {
    Renderer::Gx2::ClearDepthBuffer(Arg(Cpu, 0), Cpu->mem, static_cast<float>(Cpu->f[1]),
                                    static_cast<uint8_t>(Arg(Cpu, 1)), Arg(Cpu, 2), Desc);
}
static void GX2ClearDepthStencilEx(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyClearDepth, Renderer::Gx2::DepthBufferOffset::SizeOf);
}

static void ApplyClearBuffers(CPUState* Cpu, const uint8_t* Descs) {
    Renderer::Gx2::ClearColorBuffer(Arg(Cpu, 0), Cpu->mem, static_cast<float>(Cpu->f[1]), static_cast<float>(Cpu->f[2]),
                                    static_cast<float>(Cpu->f[3]), static_cast<float>(Cpu->f[4]), Descs);
    Renderer::Gx2::ClearDepthBuffer(Arg(Cpu, 1), Cpu->mem, static_cast<float>(Cpu->f[5]),
                                    static_cast<uint8_t>(Arg(Cpu, 2)), Arg(Cpu, 3),
                                    Descs ? Descs + Renderer::Gx2::ColorBufferOffset::SizeOf : nullptr);
}
static void GX2ClearBuffersEx(CPUState* Cpu) {
    if (!DisplayListRecording()) {
        ApplyClearBuffers(Cpu, nullptr);
        return;
    }
    const uint32_t Cb = Arg(Cpu, 0), Db = Arg(Cpu, 1);
    if (!MemoryAccessible(Cpu->mem, Cb, Renderer::Gx2::ColorBufferOffset::SizeOf) ||
        !MemoryAccessible(Cpu->mem, Db, Renderer::Gx2::DepthBufferOffset::SizeOf)) {
        return;
    }
    std::vector<uint8_t> Snap(Cpu->mem + Cb, Cpu->mem + Cb + Renderer::Gx2::ColorBufferOffset::SizeOf);
    Snap.insert(Snap.end(), Cpu->mem + Db, Cpu->mem + Db + Renderer::Gx2::DepthBufferOffset::SizeOf);
    DisplayListRecordSnapshot(ApplyClearBuffers, Cpu, Snap);
}

static void GX2SetAlphaTest(CPUState* Cpu) {
    const Renderer::Gx2::RegisterWrite W[] = {{0xA104u, ((Arg(Cpu, 0) & 1u) << 3) | (Arg(Cpu, 1) & 7u)},
                                              {0xA10Eu, FloatToWord(Cpu->f[1])}};
    Renderer::Gx2::ApplyRegisters(W, 2u);
}
static void ApplyAlphaTest(CPUState* Cpu, const uint8_t* Desc) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 8u);
    if (!D) return;
    const Renderer::Gx2::RegisterWrite W[] = {{0xA104u, ReadBeWord(D)}, {0xA10Eu, ReadBeWord(D + 4u)}};
    Renderer::Gx2::ApplyRegisters(W, 2u);
}
static void GX2SetAlphaTestReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyAlphaTest, 8u);
}

static void GX2SetBlendConstantColor(CPUState* Cpu) {
    const uint32_t W[] = {FloatToWord(Cpu->f[1]), FloatToWord(Cpu->f[2]), FloatToWord(Cpu->f[3]),
                          FloatToWord(Cpu->f[4])};
    ApplyRegisterWords(0xA105u, W, 4u);
}
static void ApplyBlendConst(CPUState* Cpu, const uint8_t* D) {
    ApplyDescriptorRegisters(Cpu, D, 0xA105u, 4u);
}
static void GX2SetBlendConstantColorReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyBlendConst, 16u);
}

static void GX2SetTVBuffer(CPUState* Cpu) {
    Renderer::Gx2::SetScanFormat(false, Arg(Cpu, 3));
}
static void GX2SetDRCBuffer(CPUState* Cpu) {
    Renderer::Gx2::SetScanFormat(true, Arg(Cpu, 3));
}
static void GX2SetTargetChannelMasks(CPUState* Cpu) {
    uint32_t Masks = 0u;
    for (unsigned I = 0; I < 8u; ++I) Masks |= (Arg(Cpu, I) & 15u) << (4u * I);
    Renderer::Gx2::SetTargetChannelMasks(Masks);
}
static void ApplyTargetChannelMasks(CPUState* Cpu, const uint8_t* Desc) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 4u);
    if (D) Renderer::Gx2::SetTargetChannelMasks(ReadBeWord(D));
}
static void GX2SetTargetChannelMasksReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyTargetChannelMasks, 4u);
}

static void ApplyColorCtrl(CPUState* Cpu, const uint8_t* Desc) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 4u);
    if (!D) return;
    const uint32_t W = ReadBeWord(D);
    ColorBlend.SetColorControl((W >> 8) & 0xFFu, ((W >> 4) & 7u) != 1u ? 1u : 0u);
    ApplyColorBlend();
}
static void ApplyBlendCtrl(CPUState* Cpu, const uint8_t* Desc) {
    const uint8_t* D = Desc ? Desc : GuestDesc(Cpu, Arg(Cpu, 0), 8u);
    if (!D) return;
    const uint32_t Target = ReadBeWord(D), W = ReadBeWord(D + 4u);
    ColorBlend.SetBlendControl(Target, W & 0x1Fu, (W >> 8) & 0x1Fu, (W >> 5) & 7u, (W >> 29) & 1u, (W >> 16) & 0x1Fu,
                               (W >> 24) & 0x1Fu, (W >> 21) & 7u);
    ApplyColorBlend();
}
static void GX2SetColorControl(CPUState* Cpu) {
    ColorBlend.SetColorControl(Arg(Cpu, 1), Arg(Cpu, 3));
    ApplyColorBlend();
}
static void GX2SetBlendControl(CPUState* Cpu) {
    ColorBlend.SetBlendControl(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), Arg(Cpu, 3), Arg(Cpu, 4), Arg(Cpu, 5),
                               Arg(Cpu, 6), Arg(Cpu, 7));
    ApplyColorBlend();
}
static void GX2SetColorControlReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyColorCtrl, 4u);
}
static void GX2SetBlendControlReg(CPUState* Cpu) {
    DescriptorCommand(Cpu, ApplyBlendCtrl, 8u);
}

void RegisterStateBuffers(CPUState* Cpu) {
#ifdef ADDR_GX2ClearColor
    OsRegister(Cpu, ADDR_GX2ClearColor, Gx2Call<GX2ClearColor, false, true, false, false>);
#endif
#ifdef ADDR_GX2ClearDepthStencilEx
    OsRegister(Cpu, ADDR_GX2ClearDepthStencilEx, Gx2Call<GX2ClearDepthStencilEx, false, true, false, false>);
#endif
#ifdef ADDR_GX2ClearBuffersEx
    OsRegister(Cpu, ADDR_GX2ClearBuffersEx, Gx2Call<GX2ClearBuffersEx, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetColorControl
    OsRegister(Cpu, ADDR_GX2SetColorControl, Gx2Call<GX2SetColorControl, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetAlphaTest
    OsRegister(Cpu, ADDR_GX2SetAlphaTest, Gx2Call<GX2SetAlphaTest, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetAlphaTestReg
    OsRegister(Cpu, ADDR_GX2SetAlphaTestReg, Gx2Call<GX2SetAlphaTestReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetBlendControl
    OsRegister(Cpu, ADDR_GX2SetBlendControl, Gx2Call<GX2SetBlendControl, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetBlendConstantColor
    OsRegister(Cpu, ADDR_GX2SetBlendConstantColor, Gx2Call<GX2SetBlendConstantColor, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetBlendConstantColorReg
    OsRegister(Cpu, ADDR_GX2SetBlendConstantColorReg, Gx2Call<GX2SetBlendConstantColorReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetTargetChannelMasks
    OsRegister(Cpu, ADDR_GX2SetTargetChannelMasks, Gx2Call<GX2SetTargetChannelMasks, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetTVBuffer
    OsRegister(Cpu, ADDR_GX2SetTVBuffer, Gx2Call<GX2SetTVBuffer, false, false, false, false>);
#endif
#ifdef ADDR_GX2SetDRCBuffer
    OsRegister(Cpu, ADDR_GX2SetDRCBuffer, Gx2Call<GX2SetDRCBuffer, false, false, false, false>);
#endif
#ifdef ADDR_GX2SetTargetChannelMasksReg
    OsRegister(Cpu, ADDR_GX2SetTargetChannelMasksReg, Gx2Call<GX2SetTargetChannelMasksReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetColorControlReg
    OsRegister(Cpu, ADDR_GX2SetColorControlReg, Gx2Call<GX2SetColorControlReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetBlendControlReg
    OsRegister(Cpu, ADDR_GX2SetBlendControlReg, Gx2Call<GX2SetBlendControlReg, false, true, false, false>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
