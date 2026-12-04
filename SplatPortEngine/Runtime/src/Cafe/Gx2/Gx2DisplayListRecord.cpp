#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/MemoryAccess.hpp"

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

void DisplayListRecord(CommandFn Fn, const CPUState* Cpu) {
    if (!DisplayListOpen()) MaybeCountListQueries(Cpu->mem, Fn, Cpu->r[3], Cpu->r[4]);
    RecordedCommand C;
    C.Fn = Fn;
    for (unsigned I = 0; I < 8u; ++I) {
        C.R[I] = Cpu->r[3u + I];
        C.F[I] = Cpu->f[1u + I];
    }
    PushRecordedCommand(std::move(C), Cpu->mem, Cpu->lr);
}

void DisplayListRecordDescriptor(DescriptorFn Fn, const CPUState* Cpu, uint32_t Bytes) {
    const uint32_t Addr = Cpu->r[3];
    if (!Addr || !MemoryAccessible(Cpu->mem, Addr, Bytes)) return;
    RecordedCommand C;
    C.DescFn = Fn;
    for (unsigned I = 0; I < 8u; ++I) {
        C.R[I] = Cpu->r[3u + I];
        C.F[I] = Cpu->f[1u + I];
    }
    C.Descriptor.assign(Cpu->mem + Addr, Cpu->mem + Addr + Bytes);
    PushRecordedCommand(std::move(C), Cpu->mem, Cpu->lr);
}

void DisplayListRecordSnapshot(DescriptorFn Fn, const CPUState* Cpu, std::span<const uint8_t> Bytes) {
    RecordedCommand C;
    C.DescFn = Fn;
    C.Descriptor.assign(Bytes.begin(), Bytes.end());
    for (unsigned I = 0; I < 8u; ++I) {
        C.R[I] = Cpu->r[3u + I];
        C.F[I] = Cpu->f[1u + I];
    }
    PushRecordedCommand(std::move(C), Cpu->mem, Cpu->lr);
}

void DisplayListRecordUniformWords(bool IsPixel, uint32_t Index, std::vector<uint32_t> Words) {
    RecordedCommand C;
    C.R[0] = IsPixel ? 1u : 0u;
    C.R[1] = Index;
    C.Words = std::move(Words);
    PushRecordedCommand(std::move(C), nullptr, 0u);
}

static void ApplyBakedRegWrite(CPUState* Cpu) {
    const Renderer::Gx2::RegisterWrite W{Cpu->r[3], Cpu->r[4]};
    Renderer::Gx2::ApplyRegisters(&W, 1u);
}

CommandFn DisplayListRegWriteFn() {
    return ApplyBakedRegWrite;
}

void DisplayListRecordRegWrite(CPUState* Cpu, uint32_t Reg, uint32_t Value) {
    RecordedCommand C;
    C.Fn = ApplyBakedRegWrite;
    C.R[0] = Reg;
    C.R[1] = Value;
    PushRecordedCommand(std::move(C), Cpu->mem, Cpu->lr);
}

static void GX2PatchDisplayList(CPUState* Cpu) {
    const uint32_t List = Arg(Cpu, 0), Type = Arg(Cpu, 1), Offset = Arg(Cpu, 2) & ~3u, Shader = Arg(Cpu, 3);
    struct FieldOffsets {
        uint32_t Test, Prog, Fallback;
    };
    static constexpr FieldOffsets Fields[7] = {{},
                                               {0x0C, 0x0C, 0x0C},
                                               {0xD4, 0xD4, 0x130},
                                               {0x50, 0x58, 0xBC},
                                               {0x50, 0x50, 0xAC},
                                               {0xA8, 0xA8, 0xE4},
                                               {0x34, 0x34, 0x80}};
    if (Type == 0u || Type > 6u || !Shader || !MemoryAccessible(Cpu->mem, Shader, Fields[Type].Fallback + 4u) ||
        !MemoryAccessible(Cpu->mem, List + Offset + 8u, 4u)) {
        return;
    }
    const auto& F = Fields[Type];
    const uint32_t Prog = Read32(Cpu->mem, Shader + (Read32(Cpu->mem, Shader + F.Test) ? F.Prog : F.Fallback));
    Write32(Cpu->mem, List + Offset + 8u, Prog >> 8);
}

void RegisterDisplayListPatch(CPUState* Cpu) {
#ifdef ADDR_GX2PatchDisplayList
    OsRegister(Cpu, ADDR_GX2PatchDisplayList, Gx2Call<GX2PatchDisplayList, false, false, true, false>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
