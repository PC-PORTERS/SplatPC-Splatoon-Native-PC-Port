#pragma once

// Umbrella: one struct per header in CoreInit/ (rule §2: at most 3
// classes per header). Include this file, not the parts.

#include "Cafe/CoreInit/McpSystemProfile.hpp"
#include "Cafe/CoreInit/UcSystemProfile.hpp"
#include "Cafe/CoreInit/DynLoadExport.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

inline constexpr uint32_t McpRegionMask = 0x77u;
inline constexpr uint32_t McpSysProdSize = 0x46u;

using OverlayMapperFn = bool (*)(void* User, uint32_t Base, uint32_t Size, bool Enable);

void RegisterCoreInit(CPUState* Cpu);
void CoreInitMemoryInit(uint8_t* Mem, bool VirginZero = false);
void CoreInitDimportRepatch(CPUState* Cpu);
uint32_t CoreInitAllocSystemBlock(uint32_t Size);
void CoreInitAlarmShutdown();
void CoreInitExitThread(CPUState* Cpu);
void DumpGuestStacks(const CPUState* MainCpu);

void SaveInit(CPUState* Cpu);
void SaveInitDir(CPUState* Cpu);
void SaveOpenFile(CPUState* Cpu);
void SaveFlushQuota(CPUState* Cpu);
void SaveMakeDir(CPUState* Cpu);
void SaveRemove(CPUState* Cpu);
void SaveGetStat(CPUState* Cpu);

void OverlaySetMapper(CPUState* Cpu, OverlayMapperFn Mapper, void* User);
void OverlayForgetArena(const CPUState* Cpu);

void McpConfigureProfile(CPUState* Cpu, const McpSystemProfile& Profile);
void McpOpen(CPUState* Cpu);
void McpClose(CPUState* Cpu);
void McpGetSysProdSettings(CPUState* Cpu);
void McpForgetArena(const CPUState* Cpu);

void UcConfigureProfile(CPUState* Cpu, const UcSystemProfile& Profile);
void UcOpen(CPUState* Cpu);
void UcClose(CPUState* Cpu);
void UcReadSysConfig(CPUState* Cpu);
void UcForgetArena(const CPUState* Cpu);

uint32_t DynLoadRegisterModule(CPUState* Cpu, std::string_view ModuleName, std::span<const DynLoadExport> Exports);
void DynLoadAcquire(CPUState* Cpu);
void DynLoadFindExport(CPUState* Cpu);
void DynLoadRelease(CPUState* Cpu);
void DynLoadForgetArena(const CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe
