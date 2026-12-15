#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Runtime {
namespace Detail {

struct GuestHookEntry {
    uint32_t Address{0};
    GuestHookFn Hook{nullptr};
};

struct GuestHookSnapshot {
    std::vector<GuestHookEntry> Entries;
};

struct GuestBodyEntry {
    uint32_t Address{0};
    void* Body{nullptr};
    bool ManifestHooked{false};
};

static std::mutex HookMutex;
static std::atomic<const GuestHookSnapshot*> HookSnap{nullptr};
static std::vector<std::unique_ptr<GuestHookSnapshot>> RetiredHookSnaps;

static std::mutex BodyMutex;
static std::vector<GuestBodyEntry> GuestBodies;
static bool BodiesSorted = true;

static void EnsureBodiesSorted() {
    if (BodiesSorted) return;
    std::stable_sort(GuestBodies.begin(), GuestBodies.end(),
                     [](const GuestBodyEntry& A, const GuestBodyEntry& B) { return A.Address < B.Address; });
    size_t WriteIdx = 0;
    for (size_t I = 0; I < GuestBodies.size(); ++I) {
        if (I + 1 < GuestBodies.size() && GuestBodies[I].Address == GuestBodies[I + 1].Address) continue;
        GuestBodies[WriteIdx++] = GuestBodies[I];
    }
    GuestBodies.resize(WriteIdx);
    BodiesSorted = true;
}

static void ReportUnhandled(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) {
    static const bool StopOnUnhandled = Utils::IsEnv("SPLATPORT_STOP_ON_UNHANDLED");
    uint64_t Occurrence = 0;
    {
        static std::mutex UnhandledMutex;
        static std::unordered_map<uint32_t, uint64_t> UnhandledCounts;
        std::lock_guard Lock(UnhandledMutex);
        Occurrence = ++UnhandledCounts[GuestAddr];
    }
    if (Occurrence > 8 && !StopOnUnhandled) {
        if ((Occurrence & (Occurrence - 1)) == 0) {
            Utils::TraceLog(Utils::LogLevel::Info, "dispatch", "unhandled 0x%08X seen %llu times (last lr=0x%08X)",
                            GuestAddr, static_cast<unsigned long long>(Occurrence), Cpu->lr);
        }
    }
    if (Occurrence <= 8 || StopOnUnhandled) {
        Utils::TraceLog(Utils::LogLevel::Warning, "dispatch",
                        "unhandled 0x%08X (lr=0x%08X r1=0x%08X ctr=0x%08X r3=0x%08X)", GuestAddr, Cpu->lr, Cpu->r[1],
                        Cpu->ctr, Cpu->r[3]);
        uint32_t Sp = Cpu->r[1];
        for (int I = 0; I < 6 && Sp >= 0x10000000u && Sp < 0x1FC10000u; ++I) {
            if (!MemoryAccessible(Mem, Sp, 8)) break;
            const uint32_t SavedLr = Read32(Mem, Sp + 4);
            const uint32_t SavedSp = Read32(Mem, Sp);
            Utils::TraceLog(Utils::LogLevel::Debug, "dispatch", "  frame[%d] lr=0x%08X", I, SavedLr);
            if (SavedSp == 0 || SavedSp == Sp) break;
            Sp = SavedSp;
        }
    }
    if (ShouldAbortUnhandled(GuestAddr, Occurrence, StopOnUnhandled)) {
        if (StopOnUnhandled) {
            Utils::TraceLog(Utils::LogLevel::Fatal, "dispatch", "Stopping at first unresolved guest dispatch");
        } else {
            Utils::TraceLog(Utils::LogLevel::Fatal, "dispatch",
                            "Aborting after %llu null (0x%08X) guest dispatches (last lr=0x%08X r1=0x%08X); "
                            "likely missing/corrupt content (e.g. Font/BmpFont_*.szs) or null object pointer",
                            static_cast<unsigned long long>(Occurrence), GuestAddr, Cpu->lr, Cpu->r[1]);
        }
        std::fflush(nullptr);
        std::_Exit(2);
    }
}

} // namespace Detail

bool ShouldAbortUnhandled(uint32_t GuestAddr, uint64_t Occurrence, bool StopOnUnhandled) {
    if (StopOnUnhandled) return true;
    return GuestAddr == 0u && Occurrence >= NullDispatchAbortThreshold;
}

void DispatchMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) {
    const uint32_t Index = GuestAddr >> 2;
    if (Index < Cpu->dispatch_size && Cpu->dispatch_table) {
        if (const HostFunc Fn = Cpu->dispatch_table[Index]) {
            Fn(Cpu);
            return;
        }
    }
    Detail::ReportUnhandled(Cpu, Mem, GuestAddr);
}

void DispatchLinkedMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) {
    DispatchMem(Cpu, Mem, GuestAddr);
}
void CallIndirectMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) {
    DispatchLinkedMem(Cpu, Mem, GuestAddr);
}
void CallMem(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr) {
    DispatchMem(Cpu, Mem, GuestAddr);
}

void Dispatch(CPUState* Cpu, uint32_t GuestAddr) {
    DispatchMem(Cpu, Cpu->mem, GuestAddr);
}
void DispatchLinked(CPUState* Cpu, uint32_t GuestAddr) {
    DispatchLinkedMem(Cpu, Cpu->mem, GuestAddr);
}
void CallIndirect(CPUState* Cpu, uint32_t GuestAddr) {
    DispatchLinked(Cpu, GuestAddr);
}
void Call(CPUState* Cpu, uint32_t GuestAddr) {
    Dispatch(Cpu, GuestAddr);
}

void RegisterFunc(CPUState* Cpu, uint32_t GuestAddr, HostFunc Fn) {
    const uint32_t Index = GuestAddr >> 2;
    if (Index < Cpu->dispatch_size && Cpu->dispatch_table) Cpu->dispatch_table[Index] = Fn;
}

GuestHookFn GetGuestHook(uint32_t GuestAddr) {
    const auto* Snap = Detail::HookSnap.load(std::memory_order_acquire);
    if (!Snap) return nullptr;
    for (const auto& Entry : Snap->Entries) {
        if (Entry.Address == GuestAddr) return Entry.Hook;
    }
    return nullptr;
}

bool SetGuestHook(uint32_t GuestAddr, GuestHookFn Hook) {
    std::lock_guard Lock(Detail::HookMutex);
    const auto* Prev = Detail::HookSnap.load(std::memory_order_relaxed);
    auto Next = std::make_unique<Detail::GuestHookSnapshot>();
    if (Prev) Next->Entries = Prev->Entries;
    bool Updated = false;
    for (auto& Entry : Next->Entries) {
        if (Entry.Address == GuestAddr) {
            Entry.Hook = Hook;
            Updated = true;
            break;
        }
    }
    if (!Updated && Hook) Next->Entries.push_back({GuestAddr, Hook});
    std::erase_if(Next->Entries, [](const Detail::GuestHookEntry& E) { return E.Hook == nullptr; });
    Detail::HookSnap.store(Next.get(), std::memory_order_release);
    Detail::RetiredHookSnaps.push_back(std::move(Next));
    return true;
}

void RegisterGuestBody(uint32_t GuestAddr, void* Body, bool ManifestHooked) {
    if (!Body) return;
    std::lock_guard Lock(Detail::BodyMutex);
    if (!Detail::GuestBodies.empty() && Detail::GuestBodies.back().Address >= GuestAddr) Detail::BodiesSorted = false;
    Detail::GuestBodies.push_back({GuestAddr, Body, ManifestHooked});
}

void* FindGuestBody(uint32_t GuestAddr, bool* OutManifestHooked) {
    std::lock_guard Lock(Detail::BodyMutex);
    Detail::EnsureBodiesSorted();
    auto It = std::lower_bound(Detail::GuestBodies.begin(), Detail::GuestBodies.end(), GuestAddr,
                               [](const Detail::GuestBodyEntry& E, uint32_t Addr) { return E.Address < Addr; });
    if (It == Detail::GuestBodies.end() || It->Address != GuestAddr) return nullptr;
    if (OutManifestHooked) *OutManifestHooked = It->ManifestHooked;
    return It->Body;
}

void ClearGuestBodies() {
    std::lock_guard Lock(Detail::BodyMutex);
    Detail::GuestBodies.clear();
    Detail::BodiesSorted = true;
}

uint32_t RunConstructors(CPUState* Cpu, uint32_t Table, uint32_t DoneFlag) {
    if (Read32(Cpu->mem, DoneFlag)) return 0;
    Write32(Cpu->mem, DoneFlag, 1u);
    uint32_t Count = 0;
    while (true) {
        const uint32_t Fn = Read32(Cpu->mem, Table + Count * 4u);
        if (!Fn) return Count;
        Dispatch(Cpu, Fn);
        ++Count;
    }
}

int32_t RunEntry(CPUState* Cpu, uint32_t Entry, uint32_t Argc, uint32_t Argv) {
    Cpu->r[3] = Argc;
    Cpu->r[4] = Argv;
    Dispatch(Cpu, Entry);
    return static_cast<int32_t>(Cpu->r[3]);
}

} // namespace SplatPortEngine::Runtime
