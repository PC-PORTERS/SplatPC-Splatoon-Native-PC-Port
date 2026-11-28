#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/HostTiming.hpp"
#include "Core/MemoryAccess.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

void RegisterThreadsBasic(CPUState* Cpu);

struct RendezvousImpl {
    std::mutex Mutex;
    std::condition_variable Arrived;
};

struct ChainHash {
    size_t operator()(const std::array<uint32_t, 4>& C) const {
        return C[0] ^ (C[1] * 31u) ^ (C[2] * 131u) ^ (C[3] * 1031u);
    }
};

struct SleepTotal {
    uint64_t Calls{0};
    uint64_t Us{0};
    double FirstS{0.0};
    double LastS{0.0};
};

static std::mutex DumpMutex;
static std::unordered_map<uint32_t, const CPUState*> LiveDumpThreads;
static std::mutex RendezvousMapMutex;
static std::unordered_map<const uint8_t*, std::unique_ptr<RendezvousImpl>> RendezvousMap;

void RegisterLiveThreadForDump(uint32_t Address, const CPUState* ThreadCpu) {
    std::lock_guard Guard(DumpMutex);
    LiveDumpThreads[Address] = ThreadCpu;
}

void UnregisterLiveThreadForDump(uint32_t Address, const CPUState* ThreadCpu) {
    std::lock_guard Guard(DumpMutex);
    const auto It = LiveDumpThreads.find(Address);
    if (It != LiveDumpThreads.end() && It->second == ThreadCpu) LiveDumpThreads.erase(It);
}

static void TraceSleep(const CPUState* Cpu, uint64_t Us) {
    static const char* const Path = [] {
        const char* Env = std::getenv("SPLATPORT_SLEEP_TRACE");
        return (Env && *Env) ? Env : std::getenv("RBREW_SLEEP_TRACE");
    }();
    if (!Path || !*Path) return;

    std::array<uint32_t, 4> Chain{};
    CaptureGuestChain(Cpu, Chain.data(), 4);

    static std::mutex Lock;
    static std::unordered_map<std::array<uint32_t, 4>, SleepTotal, ChainHash> Totals;
    static const auto Start = std::chrono::steady_clock::now();
    static auto LastDump = Start;

    std::lock_guard Guard(Lock);
    const auto Now = std::chrono::steady_clock::now();
    const double Seconds = std::chrono::duration<double>(Now - Start).count();
    auto& Total = Totals[Chain];
    if (!Total.Calls++) Total.FirstS = Seconds;
    Total.Us += Us;
    Total.LastS = Seconds;
    if (Now - LastDump < std::chrono::seconds(2)) return;
    LastDump = Now;

    std::ofstream Out(Path, std::ios::trunc);
    if (!Out) return;
    Out << "calls total_ms first_s last_s lr0 lr1 lr2 lr3\n" << std::fixed << std::setprecision(1);
    for (const auto& [C, T] : Totals) {
        Out << T.Calls << ' ' << (T.Us / 1000.0) << ' ' << T.FirstS << ' ' << T.LastS << std::hex << std::uppercase;
        for (uint32_t Lr : C) Out << ' ' << std::setw(8) << std::setfill('0') << Lr;
        Out << std::dec << '\n';
    }
}

static void OSSleepTicks(CPUState* Cpu) {
    const uint64_t Ticks = (uint64_t(Arg(Cpu, 0)) << 32) | Arg(Cpu, 1);
    const uint64_t Us = TicksToMicros(Ticks);
    TraceSleep(Cpu, Us);
    if (Us > 0) HostSleepFor(Us);
}

static void OSYieldThread(CPUState* Cpu) {
    (void)Cpu;
    std::this_thread::yield();
}

static RendezvousImpl& GetRendezvous(const CPUState* Cpu, uint32_t Address) {
    if (!Address || uint64_t(Address) + 0x10u > Cpu->guest_memory_size || !MemoryAccessible(Cpu->mem, Address, 0x10u)) {
        throw std::runtime_error("Cafe rendezvous lies outside accessible guest memory");
    }
    std::lock_guard Guard(RendezvousMapMutex);
    auto& Item = RendezvousMap[Cpu->mem + Address];
    if (!Item) Item = std::make_unique<RendezvousImpl>();
    return *Item;
}

static void OSInitRendezvous(CPUState* Cpu) {
    const uint32_t Address = Arg(Cpu, 0);
    auto& Rv = GetRendezvous(Cpu, Address);
    {
        std::lock_guard Guard(Rv.Mutex);
        for (unsigned Core = 0; Core < 3; ++Core) Write32(Cpu->mem, Address + Core * 4u, 0u);
        Write32(Cpu->mem, Address + 12u, Address);
    }
    Rv.Arrived.notify_all();
}

static void OSWaitRendezvous(CPUState* Cpu) {
    const uint32_t Address = Arg(Cpu, 0), Mask = Arg(Cpu, 1) & 7u, Core = CurrentCore();
    if (Core >= 3u) throw std::runtime_error("Cafe rendezvous has an invalid caller core");
    auto& Rv = GetRendezvous(Cpu, Address);
    std::unique_lock Lock(Rv.Mutex);
    Write32(Cpu->mem, Address + Core * 4u, 1u);
    Rv.Arrived.notify_all();
    Rv.Arrived.wait(Lock, [&] {
        for (unsigned P = 0; P < 3u; ++P) {
            if ((Mask & (1u << P)) && Read32(Cpu->mem, Address + P * 4u) != 1u) return false;
        }
        return true;
    });
    Ret(Cpu) = 1u;
}

static void OSDriver_Register(CPUState* Cpu) {
    (void)Cpu;
    Ret(Cpu) = 0u;
}

static void DumpSingleStack(const char* Name, uint32_t Id, const CPUState* Cpu) {
    char Buf[112]{};
    std::snprintf(Buf, sizeof(Buf), "%s %08X lr=%08X sp=%08X r3=%08X r4=%08X r30=%08X r31=%08X chain:", Name, Id,
                  Cpu->lr, Cpu->r[1], Cpu->r[3], Cpu->r[4], Cpu->r[30], Cpu->r[31]);
    std::string Line(Buf);
    uint32_t Sp = Cpu->r[1];
    for (int Depth = 0; Depth < 16 && Sp && MemoryAccessible(Cpu->mem, Sp, 4u); ++Depth) {
        const uint32_t Back = Read32(Cpu->mem, Sp);
        if (Back <= Sp || !MemoryAccessible(Cpu->mem, Back + 4u, 4u)) break;
        std::snprintf(Buf, sizeof(Buf), " %08X", Read32(Cpu->mem, Back + 4u));
        Line += Buf;
        Sp = Back;
    }
    Utils::TraceLog(Utils::LogLevel::Info, "stack", "%s", Line.c_str());
}

void RegisterThreads(CPUState* Cpu) {
    RegisterThreadsBasic(Cpu);
#ifdef ADDR_OSYieldThread
    OsRegister(Cpu, ADDR_OSYieldThread, OSYieldThread);
#endif
#ifdef ADDR_OSSleepTicks
    OsRegister(Cpu, ADDR_OSSleepTicks, OSSleepTicks);
#endif
#ifdef ADDR_OSWaitRendezvous
    OsRegister(Cpu, ADDR_OSWaitRendezvous, OSWaitRendezvous);
#endif
#ifdef ADDR_OSInitRendezvous
    OsRegister(Cpu, ADDR_OSInitRendezvous, OSInitRendezvous);
#endif
#ifdef ADDR_OSDriver_Register
    OsRegister(Cpu, ADDR_OSDriver_Register, OSDriver_Register);
#endif
}

} // namespace CoreInitDetail

void DumpGuestStacks(const CPUState* MainCpu) {
    if (MainCpu) CoreInitDetail::DumpSingleStack("main", 0u, MainCpu);
    std::lock_guard Guard(CoreInitDetail::DumpMutex);
    for (const auto& [Address, ThreadCpu] : CoreInitDetail::LiveDumpThreads) {
        if (ThreadCpu) CoreInitDetail::DumpSingleStack("thread", Address, ThreadCpu);
    }
}

} // namespace SplatPortEngine::Runtime::Cafe
