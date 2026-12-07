#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <atomic>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static thread_local uint32_t TlsThreadSpecific[16]{};
static std::atomic<uint32_t> MainAffinity{2};

static void OSGetCurrentThread(CPUState* Cpu) {
    const uint32_t OsAddr = ActiveOsThreadAddress();
    Ret(Cpu) = SystemThreadId ? SystemThreadId : (OsAddr ? OsAddr : MainThreadAddr);
}

static void OSGetThreadSpecific(CPUState* Cpu) {
    const uint32_t Slot = Arg(Cpu, 0);
    Ret(Cpu) = Slot < 16u ? TlsThreadSpecific[Slot] : 0u;
}

static void OSSetThreadSpecific(CPUState* Cpu) {
    const uint32_t Slot = Arg(Cpu, 0);
    if (Slot < 16u) TlsThreadSpecific[Slot] = Arg(Cpu, 1);
}

static void OSSetThreadName(CPUState* Cpu) {
    (void)Cpu;
}
static void OSSetThreadPriority(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void OSGetThreadPriority(CPUState* Cpu) {
    Ret(Cpu) = 16u;
}

static void OSInitThreadQueue(CPUState* Cpu) {
    if (Arg(Cpu, 0) && MemoryAccessible(Cpu->mem, Arg(Cpu, 0), 8u)) std::memset(Cpu->mem + Arg(Cpu, 0), 0, 8u);
}

static void OSSetThreadAffinity(CPUState* Cpu) {
    const uint32_t ThreadAddr = Arg(Cpu, 0), Affinity = Arg(Cpu, 1) & 7u;
    if (!Affinity) {
        Ret(Cpu) = 0u;
        return;
    }
    if (ThreadAddr == SystemThreadId && ThreadCoreSlot) {
        *ThreadCoreSlot = ThreadPickCore(Affinity, CurrentCore());
        Ret(Cpu) = 1u;
        return;
    }
    if (ThreadAddr == MainThreadAddr) {
        MainAffinity = Affinity;
        MainThreadCore = ThreadPickCore(Affinity, MainThreadCore.load());
        Ret(Cpu) = 1u;
        return;
    }
    if (!ThreadAddr || uint64_t(ThreadAddr) + 0x20u > Cpu->guest_memory_size ||
        !MemoryAccessible(Cpu->mem, ThreadAddr, 0x20u)) {
        Ret(Cpu) = 0u;
        return;
    }
    Ret(Cpu) = UpdateLiveThreadAffinity(ThreadAddr, Affinity) ? 1u : 0u;
}

void RegisterThreadQueryFns(CPUState* Cpu, void (*CreateFn)(CPUState*), void (*JoinFn)(CPUState*),
                            void (*ResumeFn)(CPUState*)) {
#ifdef ADDR_OSCreateThread
    OsRegister(Cpu, ADDR_OSCreateThread, CreateFn);
#endif
#ifdef ADDR_OSJoinThread
    OsRegister(Cpu, ADDR_OSJoinThread, JoinFn);
#endif
#ifdef ADDR_OSResumeThread
    OsRegister(Cpu, ADDR_OSResumeThread, ResumeFn);
#endif
#ifdef ADDR_OSGetCurrentThread
    OsRegister(Cpu, ADDR_OSGetCurrentThread, OSGetCurrentThread);
#endif
#ifdef ADDR_OSSetThreadName
    OsRegister(Cpu, ADDR_OSSetThreadName, OSSetThreadName);
#endif
#ifdef ADDR_OSSetThreadAffinity
    OsRegister(Cpu, ADDR_OSSetThreadAffinity, OSSetThreadAffinity);
#endif
#ifdef ADDR_OSSetThreadPriority
    OsRegister(Cpu, ADDR_OSSetThreadPriority, OSSetThreadPriority);
#endif
#ifdef ADDR_OSGetThreadPriority
    OsRegister(Cpu, ADDR_OSGetThreadPriority, OSGetThreadPriority);
#endif
#ifdef ADDR_OSGetThreadSpecific
    OsRegister(Cpu, ADDR_OSGetThreadSpecific, OSGetThreadSpecific);
#endif
#ifdef ADDR_OSSetThreadSpecific
    OsRegister(Cpu, ADDR_OSSetThreadSpecific, OSSetThreadSpecific);
#endif
#ifdef ADDR_OSInitThreadQueue
    OsRegister(Cpu, ADDR_OSInitThreadQueue, OSInitThreadQueue);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
