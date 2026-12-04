#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/FetchDecode.hpp"
#include "Gx2/RenderApi.hpp"

#include <cstring>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static void GX2GetVertexShaderGPRs(CPUState* Cpu) {
    Ret(Cpu) = Read32(Cpu->mem, Arg(Cpu, 0)) & 0xFFu;
}
static void GX2GetPixelShaderGPRs(CPUState* Cpu) {
    Ret(Cpu) = Read32(Cpu->mem, Arg(Cpu, 0)) & 0xFFu;
}
static void GX2GetGeometryShaderGPRs(CPUState* Cpu) {
    Ret(Cpu) = Read32(Cpu->mem, Arg(Cpu, 0)) & 0xFFu;
}
static void GX2GetVertexShaderStackEntries(CPUState* Cpu) {
    Ret(Cpu) = (Read32(Cpu->mem, Arg(Cpu, 0)) >> 8) & 0xFFu;
}
static void GX2GetPixelShaderStackEntries(CPUState* Cpu) {
    Ret(Cpu) = (Read32(Cpu->mem, Arg(Cpu, 0)) >> 8) & 0xFFu;
}
static void GX2GetGeometryShaderStackEntries(CPUState* Cpu) {
    Ret(Cpu) = (Read32(Cpu->mem, Arg(Cpu, 0)) >> 8) & 0xFFu;
}

static void GX2SetVertexShader(CPUState* Cpu) {
    Renderer::Gx2::SetVertexShader(Arg(Cpu, 0), Cpu->mem);
}
static void GX2SetPixelShader(CPUState* Cpu) {
    Renderer::Gx2::SetPixelShader(Arg(Cpu, 0), Cpu->mem);
}
static void GX2SetGeometryShader(CPUState* Cpu) {
    (void)Cpu;
}
static void GX2SetShaderModeEx(CPUState* Cpu) {
    (void)Cpu;
}

void ApplyFetchShaderFromAddr(uint8_t* Mem, uint32_t Fs) {
    const uint32_t Program = (Fs && MemoryAccessible(Mem, Fs, 0x10u)) ? Read32(Mem, Fs + 0x0Cu) : 0u;
    if (Program && Renderer::Gx2::GetActiveFetchShader() == Program) return;
    Renderer::Gx2::SetActiveFetchShader(Program);
    if (!Program || !MemoryAccessible(Mem, Fs, 0x10u)) return;

    const uint32_t Size = Read32(Mem, Fs + 0x08u);
    uint32_t Divisors[2]{};
    const bool Stepped = MemoryAccessible(Mem, Fs, 0x20u) && Read32(Mem, Fs + 0x14u) != 0u;
    if (Stepped) {
        Divisors[0] = Read32(Mem, Fs + 0x18u);
        Divisors[1] = Read32(Mem, Fs + 0x1Cu);
    }
    if (!Size || Size > 0x10000u || !MemoryAccessible(Mem, Program, Size)) return;
    if (!Stepped && Renderer::Gx2::IsFetchProgramCurrent(Program, Mem + Program, Size)) return;

    uint8_t StackId[544]{};
    const uint32_t IdSize = Size + (Stepped ? static_cast<uint32_t>(sizeof(Divisors)) : 0u);
    const uint8_t* IdPtr = nullptr;
    static thread_local std::vector<uint8_t> HeapId;
    if (!Stepped) {
        IdPtr = Mem + Program;
    } else if (IdSize <= sizeof(StackId)) {
        std::memcpy(StackId, Mem + Program, Size);
        std::memcpy(StackId + Size, Divisors, sizeof(Divisors));
        IdPtr = StackId;
    } else {
        HeapId.assign(Mem + Program, Mem + Program + Size);
        HeapId.insert(HeapId.end(), reinterpret_cast<const uint8_t*>(Divisors),
                      reinterpret_cast<const uint8_t*>(Divisors) + sizeof(Divisors));
        IdPtr = HeapId.data();
    }
    if (!Renderer::Gx2::IsFetchProgramCurrent(Program, IdPtr, IdSize)) {
        std::vector<Renderer::Gx2::R700FetchAttribute> Attribs;
        Renderer::Gx2::DecodeFetchProgram(Mem + Program, Size, Attribs, Divisors);
        Renderer::Gx2::StoreFetchAttributes(Program, Attribs, IdPtr, IdSize);
        Renderer::Gx2::SetActiveFetchShader(Program);
    }
}

static void GX2SetFetchShader(CPUState* Cpu) {
    ApplyFetchShaderFromAddr(Cpu->mem, Arg(Cpu, 0));
}

static void GX2SetAttribBuffer(CPUState* Cpu) {
    Renderer::Gx2::SetAttribBuffer(Arg(Cpu, 0), Arg(Cpu, 3), Arg(Cpu, 1), Arg(Cpu, 2));
}

static void GX2CalcFetchShaderSizeEx(CPUState* Cpu) {
    Ret(Cpu) = 16u + Arg(Cpu, 0) * 16u;
}

static void GX2InitFetchShaderEx(CPUState* Cpu) {
    const uint32_t Fs = Arg(Cpu, 0), Program = Arg(Cpu, 1), AttribCount = Arg(Cpu, 2), StreamsAddr = Arg(Cpu, 3);
    if (!Fs || !MemoryAccessible(Cpu->mem, Fs, 0x20u)) return;
    Write32(Cpu->mem, Fs + 0x00u, Arg(Cpu, 4));
    Write32(Cpu->mem, Fs + 0x08u, 16u + AttribCount * 16u);
    Write32(Cpu->mem, Fs + 0x0Cu, Program);
    Write32(Cpu->mem, Fs + 0x10u, AttribCount);
    Write32(Cpu->mem, Fs + 0x14u, 0u);
    Write32(Cpu->mem, Fs + 0x18u, 0u);
    Write32(Cpu->mem, Fs + 0x1Cu, 0u);
    Renderer::Gx2::SaveFetchShader(Program, AttribCount, StreamsAddr, Cpu->mem);
}

void RegisterShaders(CPUState* Cpu) {
    void RegisterTexturesSamplers(CPUState * Cpu);
    RegisterTexturesSamplers(Cpu);
#define GX2_NONE(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, false, false, true, false>)
#define GX2_CMD(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, true, false, false, false>)
#define GX2_STATE(name) OsRegister(Cpu, ADDR_##name, Gx2Call<name, false, false, false, false>)
#ifdef ADDR_GX2SetVertexShader
    GX2_CMD(GX2SetVertexShader);
#endif
#ifdef ADDR_GX2SetPixelShader
    GX2_CMD(GX2SetPixelShader);
#endif
#ifdef ADDR_GX2SetGeometryShader
    GX2_CMD(GX2SetGeometryShader);
#endif
#ifdef ADDR_GX2SetShaderModeEx
    GX2_CMD(GX2SetShaderModeEx);
#endif
#ifdef ADDR_GX2SetFetchShader
    GX2_CMD(GX2SetFetchShader);
#endif
#ifdef ADDR_GX2SetAttribBuffer
    GX2_CMD(GX2SetAttribBuffer);
#endif
#ifdef ADDR_GX2GetVertexShaderGPRs
    GX2_NONE(GX2GetVertexShaderGPRs);
#endif
#ifdef ADDR_GX2GetPixelShaderGPRs
    GX2_NONE(GX2GetPixelShaderGPRs);
#endif
#ifdef ADDR_GX2GetGeometryShaderGPRs
    GX2_NONE(GX2GetGeometryShaderGPRs);
#endif
#ifdef ADDR_GX2GetVertexShaderStackEntries
    GX2_NONE(GX2GetVertexShaderStackEntries);
#endif
#ifdef ADDR_GX2GetPixelShaderStackEntries
    GX2_NONE(GX2GetPixelShaderStackEntries);
#endif
#ifdef ADDR_GX2GetGeometryShaderStackEntries
    GX2_NONE(GX2GetGeometryShaderStackEntries);
#endif
#ifdef ADDR_GX2CalcFetchShaderSizeEx
    GX2_NONE(GX2CalcFetchShaderSizeEx);
#endif
#ifdef ADDR_GX2InitFetchShaderEx
    GX2_STATE(GX2InitFetchShaderEx);
#endif
#undef GX2_NONE
#undef GX2_CMD
#undef GX2_STATE
}

CommandFn ShaderHotSetVs() {
    return GX2SetVertexShader;
}
CommandFn ShaderHotSetPs() {
    return GX2SetPixelShader;
}
CommandFn ShaderHotSetAttribBuffer() {
    return GX2SetAttribBuffer;
}
CommandFn ShaderHotSetFetchShader() {
    return GX2SetFetchShader;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
