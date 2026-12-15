#pragma once

#include "CpuState.hpp"

#include <cstdint>

namespace SplatPortEngine::Runtime {

inline constexpr uint32_t DispatchMaxAddr = 0x0D000000u;
inline constexpr uint32_t DispatchEntries = DispatchMaxAddr >> 2;
inline constexpr uint64_t NullDispatchAbortThreshold = 64u;

using GuestHookFn = void (*)(CPUState* Cpu, uint32_t GuestAddr, HostFunc Original);

bool ShouldAbortUnhandled(uint32_t GuestAddr, uint64_t Occurrence, bool StopOnUnhandled);

void DispatchMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) noexcept(false);
void Dispatch(CPUState* Cpu, uint32_t GuestAddr) noexcept(false);
void DispatchLinkedMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) noexcept(false);
void DispatchLinked(CPUState* Cpu, uint32_t GuestAddr) noexcept(false);

void CallIndirectMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) noexcept(false);
void CallIndirect(CPUState* Cpu, uint32_t GuestAddr) noexcept(false);
void CallMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) noexcept(false);
void Call(CPUState* Cpu, uint32_t GuestAddr) noexcept(false);

void RegisterFunc(CPUState* Cpu, uint32_t GuestAddr, HostFunc Fn);

GuestHookFn GetGuestHook(uint32_t GuestAddr);
bool SetGuestHook(uint32_t GuestAddr, GuestHookFn Hook);

void RegisterGuestBody(uint32_t GuestAddr, void* Body, bool ManifestHooked);
void* FindGuestBody(uint32_t GuestAddr, bool* OutManifestHooked);
void ClearGuestBodies();

int32_t RunEntry(CPUState* Cpu, uint32_t Entry, uint32_t Argc, uint32_t Argv);
uint32_t RunConstructors(CPUState* Cpu, uint32_t Table, uint32_t DoneFlag);

} // namespace SplatPortEngine::Runtime
