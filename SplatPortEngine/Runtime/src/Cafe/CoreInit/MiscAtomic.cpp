#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/WriteWatch.hpp"

#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

struct GuestRecursiveLock {
    std::mutex Mutex;
    std::thread::id Owner{};
    uint32_t Depth{0};

    void Lock() {
        const auto Self = std::this_thread::get_id();
        std::lock_guard Guard(Mutex);
        if (Owner == Self) {
            ++Depth;
            return;
        }
        while (Depth != 0) {
            Mutex.unlock();
            std::this_thread::yield();
            Mutex.lock();
        }
        Owner = Self;
        Depth = 1;
    }

    bool Unlock() {
        const auto Self = std::this_thread::get_id();
        std::lock_guard Guard(Mutex);
        if (Owner != Self || Depth == 0) return false;
        if (--Depth == 0) Owner = {};
        return true;
    }
};

static GuestRecursiveLock& GhsGlobalLock() {
    static auto* Lock = new GuestRecursiveLock;
    return *Lock;
}

static GuestRecursiveLock& GhsMutexFor(uint32_t Address) {
    static std::mutex MapMutex;
    static std::unordered_map<uint32_t, std::unique_ptr<GuestRecursiveLock>> Map;
    std::lock_guard Guard(MapMutex);
    auto& Slot = Map[Address];
    if (!Slot) Slot = std::make_unique<GuestRecursiveLock>();
    return *Slot;
}

static void NotifyCacheOp(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0), Len = Arg(Cpu, 1);
    if (!Len) return;
    const uint32_t Aligned = Addr & ~31u;
    const uint64_t End = std::min<uint64_t>((uint64_t(Addr) + Len + 31ull) & ~31ull, 0x100000000ull);
    if (End > Aligned) Renderer::Gx2::NotifyGuestRegionWrite(Aligned, static_cast<uint32_t>(End - Aligned));
}

static void DCZeroRange(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0), Len = Arg(Cpu, 1);
    if (Addr && Len) {
        RequireGuestRange(Cpu, Addr, Len);
        std::memset(Cpu->mem + Addr, 0, Len);
        Renderer::Gx2::NotifyGuestRegionWrite(Addr, Len);
    }
}

static void OSBlockMove(CPUState* Cpu) {
    const uint32_t Dst = Arg(Cpu, 0), Src = Arg(Cpu, 1), Len = Arg(Cpu, 2);
    if (Dst && Src && Len) {
        RequireGuestRange(Cpu, Dst, Len);
        RequireGuestRange(Cpu, Src, Len);
        std::memmove(Cpu->mem + Dst, Cpu->mem + Src, Len);
        Renderer::Gx2::NotifyGuestRegionWrite(Dst, Len);
    }
}

static void OSBlockSet(CPUState* Cpu) {
    const uint32_t Dst = Arg(Cpu, 0), Val = Arg(Cpu, 1), Len = Arg(Cpu, 2);
    if (Dst && Len) {
        RequireGuestRange(Cpu, Dst, Len);
        std::memset(Cpu->mem + Dst, static_cast<int>(Val), Len);
        Renderer::Gx2::NotifyGuestRegionWrite(Dst, Len);
    }
}

static void MemcpyFn(CPUState* Cpu) {
    const uint32_t Dst = Arg(Cpu, 0), Src = Arg(Cpu, 1), Len = Arg(Cpu, 2);
    if (Dst && Src && Len && MemoryAccessible(Cpu->mem, Dst, Len) && MemoryAccessible(Cpu->mem, Src, Len)) {
        std::memcpy(Cpu->mem + Dst, Cpu->mem + Src, Len);
        if (Len >= 64u) Renderer::Gx2::NotifyGuestRegionWrite(Dst, Len);
    }
    Ret(Cpu) = Dst;
}

static void MemmoveFn(CPUState* Cpu) {
    const uint32_t Dst = Arg(Cpu, 0), Src = Arg(Cpu, 1), Len = Arg(Cpu, 2);
    if (Dst && Src && Len && MemoryAccessible(Cpu->mem, Dst, Len) && MemoryAccessible(Cpu->mem, Src, Len)) {
        std::memmove(Cpu->mem + Dst, Cpu->mem + Src, Len);
        if (Len >= 64u) Renderer::Gx2::NotifyGuestRegionWrite(Dst, Len);
    }
    Ret(Cpu) = Dst;
}

static void MemsetFn(CPUState* Cpu) {
    const uint32_t Dst = Arg(Cpu, 0), Val = Arg(Cpu, 1), Len = Arg(Cpu, 2);
    if (Dst && Len) {
        if (MemoryAccessible(Cpu->mem, Dst, Len)) {
            std::memset(Cpu->mem + Dst, static_cast<int>(Val), Len);
            if (Len >= 64u) Renderer::Gx2::NotifyGuestRegionWrite(Dst, Len);
        } else {
            Utils::TraceLog(Utils::LogLevel::Info, "coreinit", "memset OOB: dst=0x%08X n=0x%X", Dst, Len);
        }
    }
    Ret(Cpu) = Dst;
}

static void GhsMtxInit(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0);
    GhsMutexFor(Addr);
    if (Addr && MemoryAccessible(Cpu->mem, Addr, 4u)) Write32(Cpu->mem, Addr, Addr);
}
static void GhsMtxDst(CPUState* Cpu) {
    (void)Cpu;
}
static void GhsMtxLock(CPUState* Cpu) {
    GhsMutexFor(Arg(Cpu, 0)).Lock();
}
static void GhsMtxUnlock(CPUState* Cpu) {
    if (!GhsMutexFor(Arg(Cpu, 0)).Unlock())
        Utils::TraceLog(Utils::LogLevel::Warning, "ghs", "unlock of %08X not held by caller", Arg(Cpu, 0));
}
static void GhsFlockFile(CPUState* Cpu) {
    (void)Cpu;
}
static void GhsFlockPtr(CPUState* Cpu) {
    (void)Cpu;
}
static void GhsFunlockFile(CPUState* Cpu) {
    (void)Cpu;
}
static void GhsLockFn(CPUState* Cpu) {
    (void)Cpu;
    GhsGlobalLock().Lock();
}
static void GhsUnlockFn(CPUState* Cpu) {
    (void)Cpu;
    if (!GhsGlobalLock().Unlock()) Utils::TraceLog(Utils::LogLevel::Warning, "ghs", "global unlock not held by caller");
}
static void GhsSetErrno(CPUState* Cpu) {
    (void)Cpu;
}

void RegisterMiscAtomic(CPUState* Cpu) {
    Renderer::Gx2::EnableGuestWriteTracking(true);
#ifdef ADDR_DCFlushRange
    OsRegister(Cpu, ADDR_DCFlushRange, NotifyCacheOp);
#endif
#ifdef ADDR_DCFlushRangeNoSync
    OsRegister(Cpu, ADDR_DCFlushRangeNoSync, NotifyCacheOp);
#endif
#ifdef ADDR_DCInvalidateRange
    OsRegister(Cpu, ADDR_DCInvalidateRange, NotifyCacheOp);
#endif
#ifdef ADDR_DCStoreRange
    OsRegister(Cpu, ADDR_DCStoreRange, NotifyCacheOp);
#endif
#ifdef ADDR_DCZeroRange
    OsRegister(Cpu, ADDR_DCZeroRange, DCZeroRange);
#endif
#ifdef ADDR_OSMemoryBarrier
    OsRegister(Cpu, ADDR_OSMemoryBarrier, +[](CPUState*) {});
#endif
#ifdef ADDR_OSCoherencyBarrier
    OsRegister(Cpu, ADDR_OSCoherencyBarrier, +[](CPUState*) {});
#endif
#ifdef ADDR_OSIsAddressRangeDCValid
    OsRegister(Cpu, ADDR_OSIsAddressRangeDCValid, +[](CPUState* C) { Ret(C) = 1u; });
#endif
#ifdef ADDR_OSBlockMove
    OsRegister(Cpu, ADDR_OSBlockMove, OSBlockMove);
#endif
#ifdef ADDR_OSBlockSet
    OsRegister(Cpu, ADDR_OSBlockSet, OSBlockSet);
#endif
#ifdef ADDR_memcpy
    OsRegister(Cpu, ADDR_memcpy, MemcpyFn);
#endif
#ifdef ADDR_memmove
    OsRegister(Cpu, ADDR_memmove, MemmoveFn);
#endif
#ifdef ADDR_memset
    OsRegister(Cpu, ADDR_memset, MemsetFn);
#endif
#ifdef ADDR___ghs_mtx_init
    OsRegister(Cpu, ADDR___ghs_mtx_init, GhsMtxInit);
#endif
#ifdef ADDR___ghs_mtx_dst
    OsRegister(Cpu, ADDR___ghs_mtx_dst, GhsMtxDst);
#endif
#ifdef ADDR___ghs_mtx_lock
    OsRegister(Cpu, ADDR___ghs_mtx_lock, GhsMtxLock);
#endif
#ifdef ADDR___ghs_mtx_unlock
    OsRegister(Cpu, ADDR___ghs_mtx_unlock, GhsMtxUnlock);
#endif
#ifdef ADDR___ghs_flock_file
    OsRegister(Cpu, ADDR___ghs_flock_file, GhsFlockFile);
#endif
#ifdef ADDR___ghs_flock_ptr
    OsRegister(Cpu, ADDR___ghs_flock_ptr, GhsFlockPtr);
#endif
#ifdef ADDR___ghs_funlock_file
    OsRegister(Cpu, ADDR___ghs_funlock_file, GhsFunlockFile);
#endif
#ifdef ADDR___ghsLock
    OsRegister(Cpu, ADDR___ghsLock, GhsLockFn);
#endif
#ifdef ADDR___ghsUnlock
    OsRegister(Cpu, ADDR___ghsUnlock, GhsUnlockFn);
#endif
#ifdef ADDR___gh_set_errno
    OsRegister(Cpu, ADDR___gh_set_errno, GhsSetErrno);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
