#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/BenchmarkInput.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

CommandFn ShaderHotSetVs();
CommandFn ShaderHotSetPs();
CommandFn ShaderHotSetAttribBuffer();
CommandFn ShaderHotSetFetchShader();
void ApplyPixelTexture(CPUState* Cpu, const uint8_t* Desc);
void ApplyVertexTexture(CPUState* Cpu, const uint8_t* Desc);
void ApplyPixelSampler(CPUState* Cpu, const uint8_t* Desc);
void ApplyVertexSampler(CPUState* Cpu, const uint8_t* Desc);

static void GX2DrawEx(CPUState* Cpu) {
    Benchmark::GuestDraws.fetch_add(1u, std::memory_order_relaxed);
    Renderer::Gx2::DrawArrays(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), Cpu->mem, Arg(Cpu, 3));
}
static void GX2DrawIndexedEx(CPUState* Cpu) {
    Benchmark::GuestDraws.fetch_add(1u, std::memory_order_relaxed);
    Renderer::Gx2::DrawIndexed(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), Arg(Cpu, 3), Arg(Cpu, 4), Cpu->mem, Arg(Cpu, 5));
}
static void GX2DrawIndexedEx2(CPUState* Cpu) {
    Benchmark::GuestDraws.fetch_add(1u, std::memory_order_relaxed);
    Renderer::Gx2::DrawIndexed(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), Arg(Cpu, 3), Arg(Cpu, 4), Cpu->mem, Arg(Cpu, 5),
                               Arg(Cpu, 6));
}

static void SetUniformReg(CPUState* Cpu, bool IsPixel) {
    const uint32_t Index = Arg(Cpu, 0), Count = Arg(Cpu, 1), Src = Arg(Cpu, 2);
    if (DisplayListRecording()) {
        if (!Src || !Count || Count > 1024u || !MemoryAccessible(Cpu->mem, Src, uint64_t(Count) * 4u)) return;
        std::vector<uint32_t> Words(Count);
        for (uint32_t I = 0; I < Count; ++I) Words[I] = Read32(Cpu->mem, Src + I * 4u);
        DisplayListRecordUniformWords(IsPixel, Index, std::move(Words));
        return;
    }
    Renderer::Gx2::SetUniformReg(IsPixel, Index, Src, Count, Cpu->mem);
}
static void GX2SetVertexUniformReg(CPUState* Cpu) {
    SetUniformReg(Cpu, false);
}
static void GX2SetPixelUniformReg(CPUState* Cpu) {
    SetUniformReg(Cpu, true);
}
static void GX2SetVertexUniformBlock(CPUState* Cpu) {
    Renderer::Gx2::SetUniformBlock(false, Arg(Cpu, 0), Arg(Cpu, 2), Arg(Cpu, 1), Cpu->mem);
}
static void GX2SetPixelUniformBlock(CPUState* Cpu) {
    Renderer::Gx2::SetUniformBlock(true, Arg(Cpu, 0), Arg(Cpu, 2), Arg(Cpu, 1), Cpu->mem);
}
static void GX2SetGeometryUniformBlock(CPUState* Cpu) {
    (void)Cpu;
}

static void GX2SetStreamOutEnable(CPUState* Cpu) {
    const Renderer::Gx2::RegisterWrite W{0xA2ACu, Arg(Cpu, 0) & 1u};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}

static void ApplyStreamOutBuffer(CPUState* Cpu, const uint8_t* Desc) {
    const uint32_t Slot = ReadBeWord(Desc);
    const uint8_t* Buf = Desc + 4u;
    uint32_t Size = ReadBeWord(Buf), Base = ReadBeWord(Buf + 4u);
    if (Base == 0u) {
        Size = ReadBeWord(Buf + 16u) * ReadBeWord(Buf + 20u);
        Base = ReadBeWord(Buf + 24u);
    }
    const Renderer::Gx2::RegisterWrite W[] = {
        {0xA2B4u + Slot * 4u, Size >> 2}, {0xA2B6u + Slot * 4u, Base >> 8}, {0x7200u + Slot, Base >> 8}};
    Renderer::Gx2::ApplyRegisters(W, 3u);
    (void)Cpu;
}
static void GX2SetStreamOutBuffer(CPUState* Cpu) {
    const uint32_t Slot = Arg(Cpu, 0), Addr = Arg(Cpu, 1);
    if (Slot >= 4u || !Addr || !MemoryAccessible(Cpu->mem, Addr, 0x1Cu)) return;
    std::array<uint8_t, 0x20> Snap{};
    Snap[0] = static_cast<uint8_t>(Slot >> 24);
    Snap[1] = static_cast<uint8_t>(Slot >> 16);
    Snap[2] = static_cast<uint8_t>(Slot >> 8);
    Snap[3] = static_cast<uint8_t>(Slot);
    std::copy_n(Cpu->mem + Addr, 0x1Cu, Snap.data() + 4u);
    if (DisplayListRecording())
        DisplayListRecordSnapshot(ApplyStreamOutBuffer, Cpu, Snap);
    else
        ApplyStreamOutBuffer(Cpu, Snap.data());
}

static void ApplyStreamOutContext(CPUState* Cpu) {
    const uint32_t Val = Arg(Cpu, 2) == 0u ? Read32(Cpu->mem, Arg(Cpu, 1)) : (Arg(Cpu, 2) == 1u ? 0u : Arg(Cpu, 1));
    const Renderer::Gx2::RegisterWrite Offset{0xA2B7u + (Arg(Cpu, 0) & 3u) * 4u, Val};
    Renderer::Gx2::ApplyRegisters(&Offset, 1u);
}
static void GX2SetStreamOutContext(CPUState* Cpu) {
    CPUState Call = *Cpu;
    if (Arg(Cpu, 2) == 0u) {
        if (!Arg(Cpu, 1) || !MemoryAccessible(Cpu->mem, Arg(Cpu, 1), 0x20u)) return;
        Call.r[4] = Read32(Cpu->mem, Arg(Cpu, 1) + 0x1Cu);
        if (!Call.r[4] || !MemoryAccessible(Cpu->mem, Call.r[4], 4u)) return;
    }
    if (DisplayListRecording())
        DisplayListRecord(ApplyStreamOutContext, &Call);
    else
        ApplyStreamOutContext(&Call);
}

static void ApplySaveStreamOutContext(CPUState* Cpu) {
    Write32(Cpu->mem, Arg(Cpu, 1), Renderer::Gx2::GetRegister(0xA2B7u + (Arg(Cpu, 0) & 3u) * 4u));
}
static void GX2SaveStreamOutContext(CPUState* Cpu) {
    if (!Arg(Cpu, 1) || !MemoryAccessible(Cpu->mem, Arg(Cpu, 1), 0x20u)) return;
    CPUState Call = *Cpu;
    Call.r[4] = Read32(Cpu->mem, Arg(Cpu, 1) + 0x1Cu);
    if (!Call.r[4] || !MemoryAccessible(Cpu->mem, Call.r[4], 4u)) return;
    if (DisplayListRecording())
        DisplayListRecord(ApplySaveStreamOutContext, &Call);
    else
        ApplySaveStreamOutContext(&Call);
}

static void GX2SetPrimitiveRestartIndex(CPUState* Cpu) {
    const Renderer::Gx2::RegisterWrite W{0xA103u, Arg(Cpu, 0)};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}

void RegisterUniforms(CPUState* Cpu) {
#ifdef ADDR_GX2DrawEx
    OsRegister(Cpu, ADDR_GX2DrawEx, Gx2Call<GX2DrawEx, true, false, false, false>);
#endif
#ifdef ADDR_GX2DrawIndexedEx
    OsRegister(Cpu, ADDR_GX2DrawIndexedEx, Gx2Call<GX2DrawIndexedEx, true, false, false, false>);
#endif
#ifdef ADDR_GX2DrawIndexedEx2
    OsRegister(Cpu, ADDR_GX2DrawIndexedEx2, Gx2Call<GX2DrawIndexedEx2, true, false, false, false>);
#endif
    RegisterDrawCommands(GX2DrawIndexedEx, GX2DrawIndexedEx2, GX2DrawEx);
    RegisterHotCommands({ShaderHotSetAttribBuffer(), GX2SetVertexUniformBlock, GX2SetPixelUniformBlock,
                         ShaderHotSetVs(), ShaderHotSetPs(), ShaderHotSetFetchShader(), DisplayListRegWriteFn(),
                         ApplyPixelTexture, ApplyVertexTexture, ApplyPixelSampler, ApplyVertexSampler});
#ifdef ADDR_GX2SetVertexUniformReg
    OsRegister(Cpu, ADDR_GX2SetVertexUniformReg, Gx2Call<GX2SetVertexUniformReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetPixelUniformReg
    OsRegister(Cpu, ADDR_GX2SetPixelUniformReg, Gx2Call<GX2SetPixelUniformReg, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetVertexUniformBlock
    OsRegister(Cpu, ADDR_GX2SetVertexUniformBlock, Gx2Call<GX2SetVertexUniformBlock, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetPixelUniformBlock
    OsRegister(Cpu, ADDR_GX2SetPixelUniformBlock, Gx2Call<GX2SetPixelUniformBlock, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetGeometryUniformBlock
    OsRegister(Cpu, ADDR_GX2SetGeometryUniformBlock, Gx2Call<GX2SetGeometryUniformBlock, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetStreamOutEnable
    OsRegister(Cpu, ADDR_GX2SetStreamOutEnable, Gx2Call<GX2SetStreamOutEnable, true, false, false, false>);
#endif
#ifdef ADDR_GX2SetStreamOutBuffer
    OsRegister(Cpu, ADDR_GX2SetStreamOutBuffer, Gx2Call<GX2SetStreamOutBuffer, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetStreamOutContext
    OsRegister(Cpu, ADDR_GX2SetStreamOutContext, Gx2Call<GX2SetStreamOutContext, false, true, false, false>);
#endif
#ifdef ADDR_GX2SaveStreamOutContext
    OsRegister(Cpu, ADDR_GX2SaveStreamOutContext, Gx2Call<GX2SaveStreamOutContext, false, true, false, false>);
#endif
#ifdef ADDR_GX2SetPrimitiveRestartIndex
    OsRegister(Cpu, ADDR_GX2SetPrimitiveRestartIndex, Gx2Call<GX2SetPrimitiveRestartIndex, true, false, false, false>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
