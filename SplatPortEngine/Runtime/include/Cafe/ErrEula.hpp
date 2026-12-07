#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

struct ErrEulaSnapshot {
    uint32_t Version{0};
    uint32_t WorkMemory{0};
    uint32_t Region{0};
    uint32_t Language{0};
    uint32_t FsClient{0};
    uint32_t Controller{0};
    bool Initialized{false};
    bool HomeNix{false};
    bool PlayAppearSound{false};
    uint32_t ViewerState{0};
    int32_t ResultCode{-1};
    int32_t SelectedButton{-1};
};

// Registers native erreula.rpl exports at guest HLE thunks starting at ThunkBegin.
void RegisterErrEula(CPUState* Cpu, uint32_t ThunkBegin = 0x0CF00000u);
ErrEulaSnapshot ErrEulaGetSnapshot(const CPUState* Cpu);
void ErrEulaForgetArena(const CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe
