#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"

#include <atomic>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

struct GuestThreadExit {
    uint32_t Value;
};

struct GuestThread {
    uint32_t OsThreadAddr{0};
    uint32_t EntryAddr{0};
    CPUState Cpu{};
    std::thread HostThread;
    std::atomic<bool> Started{false};
    std::atomic<bool> Finished{false};
    std::mutex DoneMutex;
    std::condition_variable DoneCv;
    uint32_t ExitValue{0};
    std::atomic<uint32_t> Affinity{2};
    std::atomic<uint32_t> Core{1};
};

static constexpr size_t MaxPendingAffinity = 1024;
static thread_local uint32_t TlsOsThreadAddr = 0;
static thread_local bool TlsInGuestThread = false;
static thread_local GuestThread* TlsGuestThread = nullptr;

static std::mutex ThreadsMutex;
static std::unordered_map<uint32_t, std::shared_ptr<GuestThread>> ThreadMap;
static std::unordered_map<uint32_t, uint32_t> PendingAffinity;

uint32_t ActiveOsThreadAddress() {
    return TlsOsThreadAddr;
}

uint32_t ThreadPickCore(uint32_t Affinity, uint32_t Preferred) {
    Affinity &= 7u;
    if (!Affinity || (Affinity & (1u << Preferred))) return Preferred;
    return (Affinity & 1u) ? 0u : ((Affinity & 2u) ? 1u : 2u);
}

static uint32_t CurrentAffinity() {
    if (TlsGuestThread) return TlsGuestThread->Affinity.load();
    if (SystemThreadId) return 1u << CurrentCore();
    return 2u;
}

bool UpdateLiveThreadAffinity(uint32_t ThreadAddr, uint32_t Affinity) {
    std::lock_guard Guard(ThreadsMutex);
    const auto It = ThreadMap.find(ThreadAddr);
    if (It != ThreadMap.end() && !It->second->Finished.load(std::memory_order_acquire)) {
        It->second->Affinity = Affinity;
        It->second->Core = ThreadPickCore(Affinity, It->second->Core.load());
        return true;
    }
    if (!PendingAffinity.contains(ThreadAddr) && PendingAffinity.size() >= MaxPendingAffinity) return false;
    PendingAffinity[ThreadAddr] = Affinity;
    return true;
}

static void OSCreateThread(CPUState* Cpu) {
    const uint32_t ThreadAddr = Arg(Cpu, 0), EntryAddr = Arg(Cpu, 1);
    const uint32_t IntArg = Arg(Cpu, 2), PtrArg = Arg(Cpu, 3), StackTop = Arg(Cpu, 4), Attr = Arg(Cpu, 7);
    Utils::TraceLog(Utils::LogLevel::Info, "coreinit", "OSCreateThread(thread=0x%08X entry=0x%08X)", ThreadAddr,
                    EntryAddr);
    if (!ThreadAddr || !EntryAddr) {
        Ret(Cpu) = 0u;
        return;
    }

    auto Thread = std::make_shared<GuestThread>();
    Thread->OsThreadAddr = ThreadAddr;
    Thread->EntryAddr = EntryAddr;
    Thread->Cpu.mem = Cpu->mem;
    Thread->Cpu.dispatch_table = Cpu->dispatch_table;
    Thread->Cpu.dispatch_size = Cpu->dispatch_size;
    Thread->Cpu.guest_memory_size = Cpu->guest_memory_size;
    Thread->Cpu.r[1] = StackTop ? (StackTop - 8u) : 0x1FBFFFE8u;
    Thread->Cpu.r[2] = Cpu->r[2];
    Thread->Cpu.r[13] = Cpu->r[13];
    Thread->Cpu.r[3] = IntArg;
    Thread->Cpu.r[4] = PtrArg;

    uint32_t Affinity = Attr & 7u;
    if (!Affinity) Affinity = CurrentAffinity();
    Thread->Affinity = Affinity;
    Thread->Core = ThreadPickCore(Affinity, CurrentCore());
    InitializeThreadGqrs(&Thread->Cpu);

    if (MemoryAccessible(Cpu->mem, ThreadAddr, 0x20u)) Write32(Cpu->mem, ThreadAddr + 0x10u, 1u);

    std::lock_guard Guard(ThreadsMutex);
    if (auto Pending = PendingAffinity.find(ThreadAddr); Pending != PendingAffinity.end()) {
        if (!(Attr & 7u) && Pending->second) {
            Thread->Affinity = Pending->second;
            Thread->Core = ThreadPickCore(Pending->second, CurrentCore());
        }
        PendingAffinity.erase(Pending);
    }
    ThreadMap[ThreadAddr] = Thread;
    Ret(Cpu) = 1u;
}

static void RunGuestThreadBody(const std::shared_ptr<GuestThread>& Thread) {
    TlsOsThreadAddr = Thread->OsThreadAddr;
    TlsInGuestThread = true;
    TlsGuestThread = Thread.get();
    ThreadCoreSlot = &Thread->Core;
    RegisterLiveThreadForDump(Thread->OsThreadAddr, &Thread->Cpu);

    uint32_t ExitValue = 0;
    try {
        Dispatch(&Thread->Cpu, Thread->EntryAddr);
        ExitValue = Thread->Cpu.r[3];
    } catch (const GuestThreadExit& Exit) {
        ExitValue = Exit.Value;
    } catch (const std::exception& Ex) {
        Utils::TraceLog(Utils::LogLevel::Warning, "thread", "%08X failed: %s", Thread->OsThreadAddr, Ex.what());
        ExitValue = ~0u;
    } catch (...) {
        Utils::TraceLog(Utils::LogLevel::Warning, "thread", "%08X failed", Thread->OsThreadAddr);
        ExitValue = ~0u;
    }

    UnregisterLiveThreadForDump(Thread->OsThreadAddr, &Thread->Cpu);
    {
        std::lock_guard Registry(ThreadsMutex);
        const auto Current = ThreadMap.find(Thread->OsThreadAddr);
        if (Current != ThreadMap.end() && Current->second.get() == Thread.get() &&
            MemoryAccessible(Thread->Cpu.mem, Thread->OsThreadAddr, 0x20u)) {
            Write32(Thread->Cpu.mem, Thread->OsThreadAddr + 0x10u, 8u);
        }
    }
    {
        std::lock_guard DoneGuard(Thread->DoneMutex);
        Thread->ExitValue = ExitValue;
        Thread->Finished.store(true, std::memory_order_release);
    }
    Thread->DoneCv.notify_all();
    ThreadCoreSlot = nullptr;
    TlsGuestThread = nullptr;
    TlsInGuestThread = false;
}

static void OSResumeThread(CPUState* Cpu) {
    const uint32_t ThreadAddr = Arg(Cpu, 0);
    std::lock_guard Guard(ThreadsMutex);
    const auto It = ThreadMap.find(ThreadAddr);
    if (It == ThreadMap.end()) {
        Ret(Cpu) = ~0u;
        return;
    }
    const auto Thread = It->second;
    if (Thread->Started.exchange(true)) {
        Ret(Cpu) = 0u;
        return;
    }
    if (MemoryAccessible(Thread->Cpu.mem, ThreadAddr, 0x20u)) Write32(Thread->Cpu.mem, ThreadAddr + 0x10u, 2u);
    Thread->HostThread = std::thread([Thread]() { RunGuestThreadBody(Thread); });
    Thread->HostThread.detach();
    Ret(Cpu) = 1u;
}

static void OSJoinThread(CPUState* Cpu) {
    const uint32_t Address = Arg(Cpu, 0), Out = Arg(Cpu, 1);
    std::shared_ptr<GuestThread> Thread;
    {
        std::lock_guard Guard(ThreadsMutex);
        if (const auto It = ThreadMap.find(Address); It != ThreadMap.end()) Thread = It->second;
    }
    if (!Thread || Thread.get() == TlsGuestThread || !Thread->Started ||
        (Out && !MemoryAccessible(Cpu->mem, Out, 4u))) {
        Ret(Cpu) = 0u;
        return;
    }
    std::unique_lock DoneLock(Thread->DoneMutex);
    Thread->DoneCv.wait(DoneLock, [&] { return Thread->Finished.load(std::memory_order_acquire); });
    if (Out) Write32(Cpu->mem, Out, Thread->ExitValue);
    DoneLock.unlock();
    {
        std::lock_guard Registry(ThreadsMutex);
        const auto It = ThreadMap.find(Address);
        if (It != ThreadMap.end() && It->second == Thread) ThreadMap.erase(It);
    }
    Ret(Cpu) = 1u;
}

void RegisterThreadsBasic(CPUState* Cpu) {
    RegisterThreadQueryFns(Cpu, OSCreateThread, OSJoinThread, OSResumeThread);
}

} // namespace CoreInitDetail

void CoreInitExitThread(CPUState* Cpu) {
    if (CoreInitDetail::TlsInGuestThread) throw CoreInitDetail::GuestThreadExit{Cpu->r[3]};
}

} // namespace SplatPortEngine::Runtime::Cafe
