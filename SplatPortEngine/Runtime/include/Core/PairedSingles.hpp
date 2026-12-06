#pragma once

#include "Core/MemoryAccess.hpp"
#include "Core/PpcMath.hpp"
#include "Core/RuntimeC.h"
#include "CpuState.hpp"

#include <cstdint>

namespace SplatPortEngine::Runtime {

extern const bool PairedInlineEnabled;

void PsMem(CPUState* Cpu, uint8_t* Mem, uint32_t Word);
void Ps(CPUState* Cpu, uint32_t Word);
void Trap(CPUState* Cpu, uint32_t Word, uint32_t Pc);

inline int PsqSignedScale(uint32_t Scale) {
    return SplatPsqSignedScale(Scale);
}

inline double PsqFactor(uint32_t Scale, bool Store) {
    return SplatPsqFactor(Scale, Store);
}

inline void PsqStoreInt(uint8_t* __restrict Mem, uint32_t Ea, double V, double Factor, int32_t Lo, int32_t Hi,
                        bool Wide) {
    SplatPsqStoreInt(Mem, Ea, V, Factor, Lo, Hi, Wide);
}

inline void PsqStoreFloat(uint8_t* __restrict Mem, uint32_t Ea, double V) {
    SplatPsqStoreFloat(Mem, Ea, V);
}

template <uint32_t W> inline void PsConstant(CPUState* Cpu, uint8_t* __restrict Mem) {
    constexpr uint32_t Op = W >> 26;
    constexpr uint32_t D = (W >> 21) & 31u;
    constexpr uint32_t A = (W >> 16) & 31u;

    if constexpr (Op == 56 || Op == 57 || Op == 60 || Op == 61) {
        constexpr int Single = (W >> 15) & 1;
        constexpr int Update = (Op == 57 || Op == 61) ? 1 : 0;
        constexpr uint32_t GqrIdx = (W >> 12) & 7u;
        constexpr int32_t Disp = static_cast<int32_t>((W & 4095u) << 20) >> 20;
        if constexpr (Op < 60)
            SplatPsqLoad(Cpu, Mem, W, D, A, Disp, GqrIdx, Single, Update);
        else
            SplatPsqStore(Cpu, Mem, W, D, A, Disp, GqrIdx, Single, Update);
    } else if constexpr (Op == 4) {
        constexpr uint32_t B = (W >> 11) & 31u;
        constexpr uint32_t C = (W >> 6) & 31u;
        constexpr uint32_t Xo = (W >> 1) & 31u;
        constexpr int Rc = static_cast<int>(W & 1u);
        if constexpr (Xo == 10)
            SplatPsSum0(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 11)
            SplatPsSum1(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 12)
            SplatPsMuls0(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 13)
            SplatPsMuls1(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 14)
            SplatPsMadds0(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 15)
            SplatPsMadds1(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 20)
            SplatPsSub(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 21)
            SplatPsAdd(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 25)
            SplatPsMul(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 28)
            SplatPsMsub(Cpu, Mem, W, D, A, B, C, Rc);
        else if constexpr (Xo == 29)
            SplatPsMadd(Cpu, Mem, W, D, A, B, C, Rc);
        else
            SplatPsMem(Cpu, Mem, W);
    } else {
        SplatPsMem(Cpu, Mem, W);
    }
}

template <uint32_t W> inline void PsConstant(CPUState* Cpu) {
    PsConstant<W>(Cpu, Cpu->mem);
}

} // namespace SplatPortEngine::Runtime
