#pragma once

#include "Cafe/CoreInit.hpp"
#include "Core/OsCommon.hpp"
#include "Core/RuntimeApi.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

inline constexpr uint32_t MainThreadAddr = 0x50000010u;

struct WatchedOwnerStack {
    std::atomic<uint64_t> Sequence{0};
    std::atomic<uint32_t> Frames[6]{};

    void Store(const uint32_t (&In)[6]) noexcept {
        Sequence.fetch_add(1, std::memory_order_release);
        for (int I = 0; I < 6; ++I) Frames[I].store(In[I], std::memory_order_relaxed);
        Sequence.fetch_add(1, std::memory_order_release);
    }

    std::array<uint32_t, 6> Snapshot() const noexcept {
        std::array<uint32_t, 6> Out{};
        while (true) {
            const uint64_t S0 = Sequence.load(std::memory_order_acquire);
            if (S0 & 1u) continue;
            for (int I = 0; I < 6; ++I) Out[I] = Frames[I].load(std::memory_order_relaxed);
            if (Sequence.load(std::memory_order_acquire) == S0) return Out;
        }
    }
};

struct FsStatInfo {
    uint64_t Size{0};
    bool IsDirectory{false};
    bool Writable{false};
};

void RegisterMiscTime(CPUState* Cpu);
void RegisterMiscAtomic(CPUState* Cpu);
void RegisterMiscSystem(CPUState* Cpu);
void RegisterThreads(CPUState* Cpu);
void RegisterSync(CPUState* Cpu);
void RegisterAlarms(CPUState* Cpu);
void RegisterMemory(CPUState* Cpu);
void RegisterFs(CPUState* Cpu);
void RegisterOverlay(CPUState* Cpu);
void RegisterSharedData(CPUState* Cpu);

uint64_t BaseTimeTicks();
uint64_t AlarmAdd(uint64_t Base, uint64_t Delta);
uint64_t AlarmFirstPeriodic(uint64_t Start, uint64_t Period, uint64_t Now);
uint64_t AlarmNextPeriodic(uint64_t Previous, uint64_t Period, uint64_t Now);
std::chrono::steady_clock::time_point TimeoutDeadline(uint64_t Ticks, uint64_t ClockHz,
                                                      std::chrono::steady_clock::time_point Origin);

bool GuestRange(const CPUState* Cpu, uint32_t Address, uint64_t Size);
void RequireGuestRange(const CPUState* Cpu, uint32_t Address, uint64_t Size);
const char* GuestCString(const CPUState* Cpu, uint32_t Address);
void InitializeThreadGqrs(CPUState* Cpu);
void CaptureGuestChain(const CPUState* Cpu, uint32_t* Out, int Count);

void RegisterLiveThreadForDump(uint32_t Address, const CPUState* ThreadCpu);
void UnregisterLiveThreadForDump(uint32_t Address, const CPUState* ThreadCpu);

std::mutex& FsGlobalMutex();
uint32_t AllocFileHandle(FILE* File, bool Writable, uint8_t SaveSlot, const std::filesystem::path& SavePath);
bool WriteFsStat(CPUState* Cpu, uint32_t Out, const FsStatInfo& Info);
void ForEachWritableSaveHandle(uint8_t Slot, bool (*Visitor)(FILE* File));
void RegisterFsFiles(CPUState* Cpu);
const char* RemapGuestPath(const char* Guest, char* Out, size_t OutSize);
void SetFsLastError(int32_t Err);

bool ScheduleAlarmEntry(CPUState* Cpu, uint32_t Alarm, uint64_t Next, uint64_t Period, uint32_t Handler);
void CancelAlarmEntry(uint32_t Alarm);
bool EraseAlarmEntry(uint32_t Alarm);
void CancelAlarmGroupEntries(uint32_t Group);

uint8_t* HeapMemoryPtr();
uint32_t HeapAllocRaw(uint32_t Size, uint32_t Align);
uint64_t HeapAlignmentStrict(int32_t Alignment);
void TraceMemOperation(const CPUState* Cpu, const char* Name, uint32_t A0, uint32_t A1, uint32_t A2);
std::mutex& HeapStateMutex();
void ResetFrmHeaps();
void RegisterMemoryFrmHeaps(CPUState* Cpu);
uint32_t BaseHeapHandleForSlot(uint32_t Slot);
uint32_t CreateExpHeap(uint32_t Start, uint32_t Size, uint32_t Flags);
bool DestroyExpHeapHandle(uint32_t Handle);
uint32_t AllocFromExpHeapHandle(uint32_t Handle, uint32_t Size, uint32_t Align);
void FreeToExpHeapHandle(uint32_t Handle, uint32_t Memory);
uint32_t ExpHeapAllocatableSize(uint32_t Handle, uint32_t Align);
void AllocatableExpHeapFallback(CPUState* Cpu);

void RegisterThreadQueryFns(CPUState* Cpu, void (*CreateFn)(CPUState*), void (*JoinFn)(CPUState*),
                            void (*ResumeFn)(CPUState*));
uint32_t ActiveOsThreadAddress();
uint32_t ThreadPickCore(uint32_t Affinity, uint32_t Preferred);
bool UpdateLiveThreadAffinity(uint32_t ThreadAddr, uint32_t Affinity);

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
