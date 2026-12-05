#pragma once

#include <atomic>
#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime {

struct WriteObserver {
    uint8_t* Mem{nullptr};
    void (*Callback)(uint32_t Address, uint32_t Size, void* User) noexcept {nullptr};
    void* User{nullptr};
};

extern std::atomic<bool> StrictReservationsActive;
#if defined(_MSC_VER)
extern __declspec(thread) bool ThreadWriteObserved;
#else
extern thread_local bool ThreadWriteObserved;
#endif

bool OverlayAccessible(const uint8_t* Mem);
void SetOverlayAccess(uint8_t* Mem, bool Enabled);

WriteObserver SetWriteObserver(WriteObserver Observer) noexcept;
void WriteMemory(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size);
void SetStrictReservations(bool Enabled);

uint32_t LwarxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr);
void StwcxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr, uint32_t Value);
uint32_t Lwarx(CPUState* Cpu, uint32_t Addr);
void Stwcx(CPUState* Cpu, uint32_t Addr, uint32_t Value);

} // namespace SplatPortEngine::Runtime
