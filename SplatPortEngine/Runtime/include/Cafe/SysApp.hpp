#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

// Returns the 64-bit system application title ID for a product area (Japan=1, USA=2, Europe=4).
uint64_t SysAppTitleId(uint32_t Index, uint32_t ProductArea);

// Configures the console product area used by _SYSGetSystemApplicationTitleId for this arena.
void SysAppConfigureTitle(CPUState* Cpu, uint32_t ProductArea);
void SysAppForgetArena(const CPUState* Cpu);

// Registers _SYSGetSystemApplicationTitleId in the guest dispatch table.
void RegisterSysApp(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe
