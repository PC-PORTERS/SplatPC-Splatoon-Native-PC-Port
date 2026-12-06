#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameManager/Vsync.hpp"
#include "GameManager/Window.hpp"
#include "Utils.hpp"

#include <array>
#include <cstring>
#include <span>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

struct ContextRange {
    uint32_t MemoryOffset;
    uint32_t RegisterBase;
    uint32_t First;
    uint32_t Count;
};

static constexpr ContextRange ContextRanges[] = {
    {0x0000, 0x2000, 0x300, 6},    {0x0000, 0x2000, 0x900, 0x48}, {0x0000, 0x2000, 0x980, 0x48},
    {0x0000, 0x2000, 0xA00, 0x48}, {0x0000, 0x2000, 0x310, 0xC},  {0x0000, 0x2000, 0x542, 1},
    {0x0000, 0x2000, 0x235, 1},    {0x0000, 0x2000, 0x232, 2},    {0x0000, 0x2000, 0x23A, 1},
    {0x0000, 0x2000, 0x256, 1},    {0x0000, 0x2000, 0x60C, 1},    {0x0000, 0x2000, 0x5C5, 1},
    {0x0000, 0x2000, 0x2C8, 1},    {0x0000, 0x2000, 0x363, 1},    {0x0000, 0x2000, 0x404, 2},
    {0x2C00, 0xA000, 0x000, 2},    {0x2C00, 0xA000, 0x003, 3},    {0x2C00, 0xA000, 0x00A, 4},
    {0x2C00, 0xA000, 0x010, 0x38}, {0x2C00, 0xA000, 0x050, 0x34}, {0x2C00, 0xA000, 0x08E, 4},
    {0x2C00, 0xA000, 0x094, 0x40}, {0x2C00, 0xA000, 0x100, 9},    {0x2C00, 0xA000, 0x10C, 3},
    {0x2C00, 0xA000, 0x10F, 0x60}, {0x2C00, 0xA000, 0x185, 0xA},  {0x2C00, 0xA000, 0x191, 0x27},
    {0x2C00, 0xA000, 0x1E0, 9},    {0x2C00, 0xA000, 0x200, 1},    {0x2C00, 0xA000, 0x202, 7},
    {0x2C00, 0xA000, 0x0E0, 0x20}, {0x2C00, 0xA000, 0x210, 0x29}, {0x2C00, 0xA000, 0x250, 0x34},
    {0x2C00, 0xA000, 0x290, 1},    {0x2C00, 0xA000, 0x292, 2},    {0x2C00, 0xA000, 0x2A1, 1},
    {0x2C00, 0xA000, 0x2A5, 1},    {0x2C00, 0xA000, 0x2A8, 2},    {0x2C00, 0xA000, 0x2AC, 3},
    {0x2C00, 0xA000, 0x2CA, 1},    {0x2C00, 0xA000, 0x2CC, 1},    {0x2C00, 0xA000, 0x2CE, 1},
    {0x2C00, 0xA000, 0x300, 9},    {0x2C00, 0xA000, 0x30C, 1},    {0x2C00, 0xA000, 0x312, 1},
    {0x2C00, 0xA000, 0x316, 2},    {0x2C00, 0xA000, 0x343, 2},    {0x2C00, 0xA000, 0x349, 3},
    {0x2C00, 0xA000, 0x34C, 2},    {0x2C00, 0xA000, 0x351, 1},    {0x2C00, 0xA000, 0x37E, 6},
    {0x2C00, 0xA000, 0x2B4, 3},    {0x2C00, 0xA000, 0x2B8, 3},    {0x2C00, 0xA000, 0x2BC, 3},
    {0x2C00, 0xA000, 0x2C0, 3},    {0x2C00, 0xA000, 0x2C8, 1},    {0x2C00, 0xA000, 0x29B, 1},
    {0x2C00, 0xA000, 0x08C, 1},    {0x2C00, 0xA000, 0x0D5, 1},    {0x2C00, 0xA000, 0x284, 0xC},
    {0x3C00, 0xC000, 0, 0x800},    {0x5C00, 0xF880, 0, 0x60},     {0x5E00, 0xE000, 0, 0x70},
    {0x5E00, 0xE000, 0x380, 0x70}, {0x5E00, 0xE000, 0x460, 0x70}, {0x5E00, 0xE000, 0x7E0, 0x70},
    {0x5E00, 0xE000, 0x8B9, 7},    {0x5E00, 0xE000, 0x8C0, 0x70}, {0x5E00, 0xE000, 0x930, 0x70},
    {0x5E00, 0xE000, 0xCB0, 0x70}, {0x5E00, 0xE000, 0xD89, 7},    {0x9500, 0xF000, 0, 0x36},
    {0x9500, 0xF000, 0x36, 0x36},  {0x9500, 0xF000, 0x6C, 0x36},
};

static std::array<uint32_t, 3> ActiveContextState{};

template <class ReadWord> static void RestoreContextWords(ReadWord&& ReadWordFn) {
    static thread_local std::vector<Renderer::Gx2::RegisterWrite> Writes;
    Writes.clear();
    if (Writes.capacity() < 4096u) Writes.reserve(4096u);
    for (const auto& Range : ContextRanges) {
        for (uint32_t I = 0; I < Range.Count; ++I) {
            const uint32_t Idx = Range.First + I;
            Writes.push_back({Range.RegisterBase + Idx, ReadWordFn(Range.MemoryOffset + Idx * 4u)});
        }
    }
    Renderer::Gx2::ApplyRegisters(Writes.data(), Writes.size());

    std::array<uint32_t, 0x400> Uniforms{};
    for (uint32_t I = 0; I < Uniforms.size(); ++I) Uniforms[I] = ReadWordFn(0x3C00u + I * 4u);
    Renderer::Gx2::SetUniformWords(true, 0u, Uniforms.data(), static_cast<uint32_t>(Uniforms.size()));
    for (uint32_t I = 0; I < Uniforms.size(); ++I) Uniforms[I] = ReadWordFn(0x3C00u + (0x400u + I) * 4u);
    Renderer::Gx2::SetUniformWords(false, 0u, Uniforms.data(), static_cast<uint32_t>(Uniforms.size()));
}

static void WriteContextRun(uint8_t* Mem, uint32_t Address, const uint32_t* Words, uint32_t Count) {
    if (MemoryAccessible(Mem, Address, Count * 4u)) {
        std::array<uint32_t, 0x800> Be{};
        for (uint32_t I = 0; I < Count; ++I) Be[I] = Bswap32(Words[I]);
        WriteMemory(Mem, Address, Be.data(), Count * 4u);
        return;
    }
    for (uint32_t I = 0; I < Count; ++I) Write32(Mem, Address + I * 4u, Words[I]);
}

static void WriteContextState(uint8_t* Mem, uint32_t State) {
    std::array<uint32_t, 0x800> Words{};
    for (const auto& Range : ContextRanges) {
        for (uint32_t I = 0; I < Range.Count; ++I) {
            Words[I] = Renderer::Gx2::GetRegister(Range.RegisterBase + Range.First + I);
        }
        WriteContextRun(Mem, State + Range.MemoryOffset + Range.First * 4u, Words.data(), Range.Count);
    }
    for (bool Pixel : {true, false}) {
        for (uint32_t I = 0; I < 0x400u; ++I) Words[I] = Renderer::Gx2::GetUniformWord(Pixel, I);
        WriteContextRun(Mem, State + 0x3C00u + (Pixel ? 0u : 0x400u) * 4u, Words.data(), 0x400u);
    }
}

static void RestoreContextSnapshot(CPUState*, const uint8_t* Snapshot) {
    RestoreContextWords([Snapshot](uint32_t Off) { return ReadBeWord(Snapshot + Off); });
}

static void SaveActiveContext(CPUState* Cpu, uint32_t State) {
    WriteContextState(Cpu->mem, State);
    Renderer::Gx2::SaveContextState(State);
    const uint32_t ListSize = Read32(Cpu->mem, State + 0x9804u);
    if (!ListSize) return;
    const uint32_t Updated = DisplayListCreateSnapshot(Cpu, State + 0x9E00u, 0x300u, RestoreContextSnapshot,
                                                       std::span<const uint8_t>(Cpu->mem + State, 0x9800u));
    if (Updated) Write32(Cpu->mem, State + 0x9804u, Updated);
}

static void GX2Init(CPUState* Cpu) {
    if (!Renderer::Gx2::GetAsyncWindow()) GameManager::OpenPlatformWindow();
    Ret(Cpu) = 1u;
}

static void GX2SetContextState(CPUState* Cpu) {
    const uint32_t State = Arg(Cpu, 0);
    if (!State) return;
    const uint32_t Core = CurrentCore();
    if (Core >= ActiveContextState.size() || !MemoryAccessible(Cpu->mem, State, 0xA100u)) return;
    uint32_t& Active = ActiveContextState[Core];
    if (Active == State) return;
    if (Active && MemoryAccessible(Cpu->mem, Active, 0xA100u)) SaveActiveContext(Cpu, Active);
    const uint32_t ListSize = Read32(Cpu->mem, State + 0x9804u);
    if (ListSize) {
        DisplayListCall(Cpu, State + 0x9E00u, ListSize);
    } else {
        RestoreContextWords([Cpu, State](uint32_t Off) { return Read32(Cpu->mem, State + Off); });
    }
    Renderer::Gx2::RestoreContextState(State, Cpu->mem);
    Active = State;
}

static void GX2SetContextStateCall(CPUState* Cpu) {
    if (!Arg(Cpu, 0)) return;
    const uint32_t Core = CurrentCore();
    static const bool Sync = [] {
        const std::string V = Utils::GetEnv("SPLATPORT_CONTEXT_STATE_SYNC");
        return !V.empty() && V[0] == '1';
    }();
    const bool AsyncRecord = !Sync && GameManager::SwapCountAtomic().load(std::memory_order_relaxed) >= 120u &&
                             !DisplayListOpen() && Renderer::Gx2::IsAsyncQueueActive();
    if (!AsyncRecord && Core < ActiveContextState.size() && ActiveContextState[Core] == Arg(Cpu, 0)) return;
    if (AsyncRecord) {
        DisplayListRecord(GX2SetContextState, Cpu);
        return;
    }
    Gx2Call<GX2SetContextState, true, false, false, true>(Cpu);
}

static void GX2GetContextStateDisplayList(CPUState* Cpu) {
    if (!Arg(Cpu, 0) || !MemoryAccessible(Cpu->mem, Arg(Cpu, 0), 0xA100u)) return;
    if (Arg(Cpu, 1)) Write32(Cpu->mem, Arg(Cpu, 1), Arg(Cpu, 0) + 0x9E00u);
    if (Arg(Cpu, 2)) Write32(Cpu->mem, Arg(Cpu, 2), Read32(Cpu->mem, Arg(Cpu, 0) + 0x9804u));
}

static void GX2GetContextStateDisplayListCall(CPUState* Cpu) {
    if (Renderer::Gx2::IsAsyncQueueActive()) {
        Renderer::Gx2::RunOnRenderThread(true, [] {}, ThreadCoreSlot);
    }
    GX2GetContextStateDisplayList(Cpu);
}

static void GX2SetDefaultState(CPUState* Cpu) {
    if (DisplayListRecording())
        DisplayListRecord(ApplyNativeDefaultState, Cpu);
    else
        ApplyNativeDefaultState(Cpu);
}

static void GX2SetupContextStateEx(CPUState* Cpu) {
    const uint32_t State = Arg(Cpu, 0), Flags = Arg(Cpu, 1);
    if (!State || !MemoryAccessible(Cpu->mem, State, 0xA100u)) return;
    for (uint32_t& Active : ActiveContextState) {
        if (Active == State) Active = 0u;
    }
    GX2SetDefaultState(Cpu);
    std::memset(Cpu->mem + State, 0, 0xA100u);
    Write32(Cpu->mem, State + 0x9800u, Flags & 1u);
    Write32(Cpu->mem, State + 0x9808u, 0u);
    WriteContextState(Cpu->mem, State);
    Renderer::Gx2::SaveContextState(State);
    if ((Flags & 2u) == 0u) {
        const uint32_t Size = DisplayListCreateSnapshot(Cpu, State + 0x9E00u, 0x300u, RestoreContextSnapshot,
                                                        std::span<const uint8_t>(Cpu->mem + State, 0x9800u));
        Write32(Cpu->mem, State + 0x9804u, Size);
    }
}

static void GX2TempGetGPUVersion(CPUState* Cpu) {
    Ret(Cpu) = 2u;
}

void RegisterContext(CPUState* Cpu) {
#ifdef ADDR_GX2Init
    OsRegister(Cpu, ADDR_GX2Init, GX2Init);
#endif
#ifdef ADDR_GX2SetContextState
    OsRegister(Cpu, ADDR_GX2SetContextState, GX2SetContextStateCall);
#endif
#ifdef ADDR_GX2GetContextStateDisplayList
    OsRegister(Cpu, ADDR_GX2GetContextStateDisplayList, GX2GetContextStateDisplayListCall);
#endif
#ifdef ADDR_GX2SetDefaultState
    OsRegister(Cpu, ADDR_GX2SetDefaultState, GX2SetDefaultState);
#endif
#ifdef ADDR_GX2SetupContextStateEx
    OsRegister(Cpu, ADDR_GX2SetupContextStateEx, GX2SetupContextStateEx);
#endif
#ifdef ADDR_GX2TempGetGPUVersion
    OsRegister(Cpu, ADDR_GX2TempGetGPUVersion, GX2TempGetGPUVersion);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
