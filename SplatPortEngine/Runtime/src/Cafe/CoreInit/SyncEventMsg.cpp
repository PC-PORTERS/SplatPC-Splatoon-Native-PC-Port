#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

void RegisterSyncMutexAndCond(CPUState* Cpu);

struct SemImpl {
    std::mutex Mtx;
    std::condition_variable Cv;
    int32_t Count{0};
};

struct EventImpl {
    std::mutex Mtx;
    std::condition_variable Cv;
    bool Signaled{false};
    bool AutoReset{false};
};

struct MsgQueueImpl {
    std::mutex Mtx;
    std::condition_variable NotEmpty;
    std::condition_variable NotFull;
    uint32_t BufAddr{0};
    uint32_t Capacity{0};
    uint32_t Head{0};
    uint32_t Count{0};
};

static constexpr uint32_t MessageQueueTag = 0x6D536751u;
static constexpr uint32_t MessageSize = 0x10u;
static constexpr uint32_t MessageFlagBlocking = 1u;
static constexpr uint32_t MessageFlagHighPriority = 2u;

static std::mutex SemMapLock;
static std::unordered_map<uint32_t, std::unique_ptr<SemImpl>> Semaphores;
static std::mutex EventMapLock;
static std::unordered_map<uint32_t, std::unique_ptr<EventImpl>> Events;
static std::mutex QueueMapLock;
static std::unordered_map<uint32_t, std::unique_ptr<MsgQueueImpl>> Queues;

template <class T>
static T* CachedSyncLookup(uint32_t Addr, std::mutex& Lock, std::unordered_map<uint32_t, std::unique_ptr<T>>& Map) {
    struct CacheEntry {
        uint32_t Address{0};
        T* Object{nullptr};
    };
    thread_local std::array<CacheEntry, 64> Recent{};
    auto& Cached = Recent[((Addr >> 2) ^ (Addr >> 10)) & (Recent.size() - 1u)];
    if (Cached.Object && Cached.Address == Addr) return Cached.Object;

    std::lock_guard Guard(Lock);
    auto& Slot = Map[Addr];
    if (!Slot) Slot = std::make_unique<T>();
    Cached = {Addr, Slot.get()};
    return Slot.get();
}

static SemImpl* GetSem(uint32_t Ptr) {
    return CachedSyncLookup(Ptr, SemMapLock, Semaphores);
}
static EventImpl* GetEvent(uint32_t Ptr) {
    return CachedSyncLookup(Ptr, EventMapLock, Events);
}
static MsgQueueImpl* GetQueue(uint32_t Ptr) {
    return CachedSyncLookup(Ptr, QueueMapLock, Queues);
}

static void OSInitSemaphore(CPUState* Cpu) {
    SemImpl* Sem = GetSem(Arg(Cpu, 0));
    std::lock_guard Lock(Sem->Mtx);
    Sem->Count = static_cast<int32_t>(Arg(Cpu, 1));
}
static void OSWaitSemaphore(CPUState* Cpu) {
    SemImpl* Sem = GetSem(Arg(Cpu, 0));
    std::unique_lock Lock(Sem->Mtx);
    Sem->Cv.wait(Lock, [Sem] { return Sem->Count > 0; });
    --Sem->Count;
}
static void OSSignalSemaphore(CPUState* Cpu) {
    SemImpl* Sem = GetSem(Arg(Cpu, 0));
    {
        std::lock_guard Lock(Sem->Mtx);
        ++Sem->Count;
    }
    Sem->Cv.notify_one();
}

static void OSInitEvent(CPUState* Cpu) {
    EventImpl* Ev = GetEvent(Arg(Cpu, 0));
    std::lock_guard Lock(Ev->Mtx);
    Ev->Signaled = Arg(Cpu, 1) != 0;
    Ev->AutoReset = Arg(Cpu, 2) != 0;
}
static void OSSignalEvent(CPUState* Cpu) {
    EventImpl* Ev = GetEvent(Arg(Cpu, 0));
    {
        std::lock_guard Lock(Ev->Mtx);
        Ev->Signaled = true;
    }
    Ev->Cv.notify_all();
}
static void OSResetEvent(CPUState* Cpu) {
    EventImpl* Ev = GetEvent(Arg(Cpu, 0));
    std::lock_guard Lock(Ev->Mtx);
    Ev->Signaled = false;
}
static void OSWaitEvent(CPUState* Cpu) {
    EventImpl* Ev = GetEvent(Arg(Cpu, 0));
    std::unique_lock Lock(Ev->Mtx);
    Ev->Cv.wait(Lock, [Ev] { return Ev->Signaled; });
    if (Ev->AutoReset) Ev->Signaled = false;
}
static void OSWaitEventWithTimeout(CPUState* Cpu) {
    EventImpl* Ev = GetEvent(Arg(Cpu, 0));
    const int64_t Ticks = static_cast<int64_t>((uint64_t(Cpu->r[5]) << 32) | Cpu->r[6]);
    std::unique_lock Lock(Ev->Mtx);
    bool Signaled = Ev->Signaled;
    if (!Signaled && Ticks > 0) {
        const auto Deadline =
            TimeoutDeadline(static_cast<uint64_t>(Ticks), TimerClock, std::chrono::steady_clock::now());
        Signaled = Ev->Cv.wait_until(Lock, Deadline, [Ev] { return Ev->Signaled; });
    }
    if (Signaled && Ev->AutoReset) Ev->Signaled = false;
    Ret(Cpu) = Signaled ? 1u : 0u;
}

static void MirrorQueue(CPUState* Cpu, uint32_t Addr, const MsgQueueImpl* Q) {
    Write32(Cpu->mem, Addr + 0x34u, Q->Head);
    Write32(Cpu->mem, Addr + 0x38u, Q->Count);
}
static void CopyMessage(CPUState* Cpu, uint32_t To, uint32_t From) {
    RequireGuestRange(Cpu, To, MessageSize);
    RequireGuestRange(Cpu, From, MessageSize);
    for (uint32_t Off = 0; Off < MessageSize; Off += 4u) Write32(Cpu->mem, To + Off, Read32(Cpu->mem, From + Off));
}

static void OSInitMessageQueue(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0), Buf = Arg(Cpu, 1), Cap = Arg(Cpu, 2);
    RequireGuestRange(Cpu, Addr, 0x3Cu);
    if (!Cap || !Buf) throw std::runtime_error("OSInitMessageQueue requires a message array");
    RequireGuestRange(Cpu, Buf, uint64_t(Cap) * MessageSize);
    MsgQueueImpl* Q = GetQueue(Addr);
    std::lock_guard Lock(Q->Mtx);
    Q->BufAddr = Buf;
    Q->Capacity = Cap;
    Q->Head = 0u;
    Q->Count = 0u;
    std::memset(Cpu->mem + Addr, 0, 0x3Cu);
    Write32(Cpu->mem, Addr, MessageQueueTag);
    Write32(Cpu->mem, Addr + 0x2Cu, Buf);
    Write32(Cpu->mem, Addr + 0x30u, Cap);
    MirrorQueue(Cpu, Addr, Q);
}

static void OSSendMessage(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0), Msg = Arg(Cpu, 1), Flags = Arg(Cpu, 2);
    MsgQueueImpl* Q = GetQueue(Addr);
    std::unique_lock Lock(Q->Mtx);
    if (!Q->Capacity) throw std::runtime_error("OSSendMessage on an uninitialized queue");
    if (Flags & MessageFlagBlocking)
        Q->NotFull.wait(Lock, [Q] { return Q->Count < Q->Capacity; });
    else if (Q->Count >= Q->Capacity) {
        Ret(Cpu) = 0u;
        return;
    }
    uint32_t Index = 0;
    if (Flags & MessageFlagHighPriority) {
        Q->Head = Q->Head ? (Q->Head - 1u) : (Q->Capacity - 1u);
        Index = Q->Head;
    } else {
        Index = (Q->Head + Q->Count) % Q->Capacity;
    }
    CopyMessage(Cpu, Q->BufAddr + Index * MessageSize, Msg);
    ++Q->Count;
    MirrorQueue(Cpu, Addr, Q);
    Lock.unlock();
    Q->NotEmpty.notify_all();
    Ret(Cpu) = 1u;
}

static void OSReceiveMessage(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0), Out = Arg(Cpu, 1), Flags = Arg(Cpu, 2);
    MsgQueueImpl* Q = GetQueue(Addr);
    std::unique_lock Lock(Q->Mtx);
    if (Flags & MessageFlagBlocking)
        Q->NotEmpty.wait(Lock, [Q] { return Q->Count > 0; });
    else if (Q->Count == 0) {
        Ret(Cpu) = 0u;
        return;
    }
    CopyMessage(Cpu, Out, Q->BufAddr + Q->Head * MessageSize);
    Q->Head = (Q->Head + 1u) % Q->Capacity;
    --Q->Count;
    MirrorQueue(Cpu, Addr, Q);
    Lock.unlock();
    Q->NotFull.notify_all();
    Ret(Cpu) = 1u;
}

void RegisterSync(CPUState* Cpu) {
    RegisterSyncMutexAndCond(Cpu);
#ifdef ADDR_OSInitSemaphore
    OsRegister(Cpu, ADDR_OSInitSemaphore, OSInitSemaphore);
#endif
#ifdef ADDR_OSWaitSemaphore
    OsRegister(Cpu, ADDR_OSWaitSemaphore, OSWaitSemaphore);
#endif
#ifdef ADDR_OSSignalSemaphore
    OsRegister(Cpu, ADDR_OSSignalSemaphore, OSSignalSemaphore);
#endif
#ifdef ADDR_OSInitEvent
    OsRegister(Cpu, ADDR_OSInitEvent, OSInitEvent);
#endif
#ifdef ADDR_OSWaitEvent
    OsRegister(Cpu, ADDR_OSWaitEvent, OSWaitEvent);
#endif
#ifdef ADDR_OSSignalEvent
    OsRegister(Cpu, ADDR_OSSignalEvent, OSSignalEvent);
#endif
#ifdef ADDR_OSResetEvent
    OsRegister(Cpu, ADDR_OSResetEvent, OSResetEvent);
#endif
#ifdef ADDR_OSWaitEventWithTimeout
    OsRegister(Cpu, ADDR_OSWaitEventWithTimeout, OSWaitEventWithTimeout);
#endif
#ifdef ADDR_OSInitMessageQueue
    OsRegister(Cpu, ADDR_OSInitMessageQueue, OSInitMessageQueue);
#endif
#ifdef ADDR_OSSendMessage
    OsRegister(Cpu, ADDR_OSSendMessage, OSSendMessage);
#endif
#ifdef ADDR_OSReceiveMessage
    OsRegister(Cpu, ADDR_OSReceiveMessage, OSReceiveMessage);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
