#include "Core/RuntimeApi.hpp"

#include <math.h>
#include <stdint.h>
#include <string.h>

SPLAT_GUEST_BODY uint32_t SplatTestC11Helper(CPUState* SPLAT_RESTRICT Cpu, uint8_t* SPLAT_RESTRICT Mem,
                                             int UnreachableFlag) {
    if (UnreachableFlag) {
        SPLAT_UNREACHABLE();
    }
    SplatWrite32(Mem, 0x100u, 0x11223344u);
    const uint32_t ReadBack = SplatRead32(Mem, 0x100u);

    Cpu->gqr[2] = 0x00000000u;
    Cpu->r[3] = 0x200u;
    SplatWriteF32(Mem, 0x200u, 1.5);
    SplatWriteF32(Mem, 0x204u, 2.5);
    SplatPsqLoad(Cpu, Mem, 0xE0230000u, 1u, 3u, 0, 2u, 0, 0);
    SplatPsAdd(Cpu, Mem, 0x1021082Au, 2u, 1u, 1u, 0u, 0);
    SplatPsqStore(Cpu, Mem, 0xF0430010u, 2u, 3u, 16, 2u, 0, 0);

    double Tmp = 0.0;
    SplatFctiwzPtr(Cpu, &Tmp, Cpu->f[2], true);
    const uint32_t LowWord = SplatFprLowWord(Tmp);
    const double P0 = SplatReadF32(Mem, 0x210u);
    const double P1 = SplatReadF32(Mem, 0x214u);
    if (fabs(P0 - 3.0) > 1e-5 || fabs(P1 - 5.0) > 1e-5) {
        return 0u;
    }
    if (LowWord != 3u) {
        return 0u;
    }
    return ReadBack;
}

uint32_t SplatTestC11Smoke(void) {
    uint8_t Arena[0x400];
    memset(Arena, 0, sizeof(Arena));
    CPUState Cpu;
    memset(&Cpu, 0, sizeof(Cpu));
    Cpu.mem = Arena;
    Cpu.guest_memory_size = sizeof(Arena);
    SplatInitThreadGqrs(&Cpu);
    return SplatTestC11Helper(&Cpu, Arena, 0);
}
