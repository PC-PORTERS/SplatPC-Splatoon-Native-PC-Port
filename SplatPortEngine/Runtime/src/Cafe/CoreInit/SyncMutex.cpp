#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

template <class T>
static T* SyncObject(uint32_t Address, std::mutex& RegistryLock, std::unordered_map<uint32_t, T*>& Registry) {
    struct CacheEntry {
        uint32_t Address{0};
        T* Object{nullptr};
    };
    thread_local std::array<CacheEntry, 64> Recent{};
    auto& Slot = Recent[((Address >> 2) ^ (Address >> 10)) & (Recent.size() - 1)];
    if (Slot.Object && Slot.Address == Address) return Slot.Object;

    std::lock_guard Lock(RegistryLock);
    const auto It = Registry.find(Address);
    T* Object = nullptr;
    if (It != Registry.end()) {
        Object = It->second;
    } else {
        auto Owned = std::make_unique<T>();
        Registry.emplace(Address, Owned.get());
        Object = Owned.release();
    }
    Slot = {Address, Object};
    return Object;
}

struct MutexImpl {
    std::recursive_mutex M;
    WatchedOwnerStack OwnerStack;
};

struct CondImpl {
    std::mutex Mtx;
    std::condition_variable Cv;
};

static std::mutex MutexMapLock;
static std::unordered_map<uint32_t, MutexImpl*> Mutexes;
static std::mutex CondMapLock;
static std::unordered_map<uint32_t, CondImpl*> CondVars;

static const bool MutexWatchEnabled = [] {
    const char* V = std::getenv("SPLATPORT_MUTEX_WATCH");
    if (!V || !*V) V = std::getenv("RBREW_MUTEX_WATCH");
    return V && *V == '1';
}();

static MutexImpl* GetMutex(uint32_t Ptr) {
    return SyncObject(Ptr, MutexMapLock, Mutexes);
}
static CondImpl* GetCond(uint32_t Ptr) {
    return SyncObject(Ptr, CondMapLock, CondVars);
}

static void LockWatched(CPUState* Cpu, MutexImpl* Md, uint32_t Address) {
    if (!Md->M.try_lock()) {
        const auto Start = std::chrono::steady_clock::now();
        bool Reported = false;
        while (!Md->M.try_lock()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (!Reported && std::chrono::steady_clock::now() - Start > std::chrono::seconds(3)) {
                Reported = true;
                uint32_t Mine[6]{};
                CaptureGuestChain(Cpu, Mine, 6);
                const auto Owner = Md->OwnerStack.Snapshot();
                Utils::TraceLog(Utils::LogLevel::Warning, "mutex",
                                "%08X blocked 3s; waiter %08X %08X %08X %08X %08X %08X; owner %08X %08X %08X %08X "
                                "%08X %08X",
                                Address, Mine[0], Mine[1], Mine[2], Mine[3], Mine[4], Mine[5], Owner[0], Owner[1],
                                Owner[2], Owner[3], Owner[4], Owner[5]);
            }
        }
    }
    uint32_t Owner[6]{};
    CaptureGuestChain(Cpu, Owner, 6);
    Md->OwnerStack.Store(Owner);
}

static void LockGuestMutex(CPUState* Cpu, uint32_t Address) {
    MutexImpl* Md = GetMutex(Address);
    if (MutexWatchEnabled)
        LockWatched(Cpu, Md, Address);
    else
        Md->M.lock();
}

static void OSInitMutex(CPUState* Cpu) {
    GetMutex(Arg(Cpu, 0));
}
static void OSLockMutex(CPUState* Cpu) {
    LockGuestMutex(Cpu, Arg(Cpu, 0));
}
static void OSUnlockMutex(CPUState* Cpu) {
    GetMutex(Arg(Cpu, 0))->M.unlock();
}
static void OSTryLockMutex(CPUState* Cpu) {
    Ret(Cpu) = GetMutex(Arg(Cpu, 0))->M.try_lock() ? 1u : 0u;
}

static void OSFastMutex_Init(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0);
    GetMutex(Addr);
    if (Addr && MemoryAccessible(Cpu->mem, Addr, 0x20u)) std::memset(Cpu->mem + Addr, 0, 0x20u);
}
static void OSFastMutex_Lock(CPUState* Cpu) {
    LockGuestMutex(Cpu, Arg(Cpu, 0));
}
static void OSFastMutex_Unlock(CPUState* Cpu) {
    GetMutex(Arg(Cpu, 0))->M.unlock();
}
static void OSFastMutex_TryLock(CPUState* Cpu) {
    Ret(Cpu) = GetMutex(Arg(Cpu, 0))->M.try_lock() ? 1u : 0u;
}

static void OSInitCond(CPUState* Cpu) {
    GetCond(Arg(Cpu, 0));
}
static void OSSignalCond(CPUState* Cpu) {
    CondImpl* Cd = GetCond(Arg(Cpu, 0));
    { std::lock_guard Lock(Cd->Mtx); }
    Cd->Cv.notify_one();
}
static void OSBroadcastCond(CPUState* Cpu) {
    CondImpl* Cd = GetCond(Arg(Cpu, 0));
    { std::lock_guard Lock(Cd->Mtx); }
    Cd->Cv.notify_all();
}
static void OSWaitCond(CPUState* Cpu) {
    CondImpl* Cd = GetCond(Arg(Cpu, 0));
    MutexImpl* Md = GetMutex(Arg(Cpu, 1));
    std::unique_lock Lock(Cd->Mtx);
    Md->M.unlock();
    Cd->Cv.wait(Lock);
    Lock.unlock();
    Md->M.lock();
}

void RegisterSyncMutexAndCond(CPUState* Cpu) {
#ifdef ADDR_OSInitMutex
    OsRegister(Cpu, ADDR_OSInitMutex, OSInitMutex);
#endif
#ifdef ADDR_OSLockMutex
    OsRegister(Cpu, ADDR_OSLockMutex, OSLockMutex);
#endif
#ifdef ADDR_OSUnlockMutex
    OsRegister(Cpu, ADDR_OSUnlockMutex, OSUnlockMutex);
#endif
#ifdef ADDR_OSTryLockMutex
    OsRegister(Cpu, ADDR_OSTryLockMutex, OSTryLockMutex);
#endif
#ifdef ADDR_OSFastMutex_Init
    OsRegister(Cpu, ADDR_OSFastMutex_Init, OSFastMutex_Init);
#endif
#ifdef ADDR_OSFastMutex_Lock
    OsRegister(Cpu, ADDR_OSFastMutex_Lock, OSFastMutex_Lock);
#endif
#ifdef ADDR_OSFastMutex_Unlock
    OsRegister(Cpu, ADDR_OSFastMutex_Unlock, OSFastMutex_Unlock);
#endif
#ifdef ADDR_OSFastMutex_TryLock
    OsRegister(Cpu, ADDR_OSFastMutex_TryLock, OSFastMutex_TryLock);
#endif
#ifdef ADDR_OSInitCond
    OsRegister(Cpu, ADDR_OSInitCond, OSInitCond);
#endif
#ifdef ADDR_OSWaitCond
    OsRegister(Cpu, ADDR_OSWaitCond, OSWaitCond);
#endif
#ifdef ADDR_OSSignalCond
    OsRegister(Cpu, ADDR_OSSignalCond, OSSignalCond);
#endif
#ifdef ADDR_OSBroadcastCond
    OsRegister(Cpu, ADDR_OSBroadcastCond, OSBroadcastCond);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
