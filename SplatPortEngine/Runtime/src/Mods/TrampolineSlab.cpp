#include "Mods/TrampolineDetail.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace SplatPortEngine::Runtime::Mods::TrampolineDetail {

static std::vector<ExecSlab>& Slabs() {
    static std::vector<ExecSlab> Instance;
    return Instance;
}

std::mutex& TrampolineMutex() {
    static std::mutex M;
    return M;
}

std::vector<ActiveTrampoline>& ActiveTrampolines() {
    static std::vector<ActiveTrampoline> List;
    return List;
}

uint64_t AllocateTrampolineId() {
    static uint64_t NextId = 1;
    return NextId++;
}

bool InRel32Range(const void* FromEnd, const void* To) {
    const intptr_t Delta = reinterpret_cast<intptr_t>(To) - reinterpret_cast<intptr_t>(FromEnd);
    return Delta >= INT32_MIN && Delta <= INT32_MAX;
}

bool WithinSearchWindow(const void* A, const void* B) {
    const intptr_t Delta = reinterpret_cast<intptr_t>(A) - reinterpret_cast<intptr_t>(B);
    return Delta >= -MaxNearDistance && Delta <= MaxNearDistance;
}

static uint8_t* AllocNearSlab(const void* Anchor, size_t MinBytes) {
    const size_t Size = std::max(SlabSize, (MinBytes + 4095u) & ~size_t(4095u));
#if defined(_WIN32)
    if (!Anchor)
        return static_cast<uint8_t*>(VirtualAlloc(nullptr, Size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    SYSTEM_INFO Si{};
    GetSystemInfo(&Si);
    const uintptr_t Gran = std::max<uintptr_t>(Si.dwAllocationGranularity, 0x10000u);
    const uintptr_t Center = reinterpret_cast<uintptr_t>(Anchor);
    const uintptr_t Low = Center > uintptr_t(MaxNearDistance) ? (Center - uintptr_t(MaxNearDistance)) : Gran;
    const uintptr_t High = Center + uintptr_t(MaxNearDistance);
    for (uintptr_t Addr = Center; Addr < High;) {
        MEMORY_BASIC_INFORMATION Mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(Addr), &Mbi, sizeof(Mbi)) == 0) break;
        const uintptr_t RegBase = reinterpret_cast<uintptr_t>(Mbi.BaseAddress);
        const uintptr_t RegEnd = RegBase + Mbi.RegionSize;
        if (Mbi.State == MEM_FREE) {
            const uintptr_t Cand = (std::max(Addr, RegBase) + Gran - 1u) & ~(Gran - 1u);
            if (Cand >= Gran && Cand + Size <= RegEnd && Cand + Size <= High) {
                if (void* Mem = VirtualAlloc(reinterpret_cast<void*>(Cand), Size, MEM_COMMIT | MEM_RESERVE,
                                             PAGE_EXECUTE_READWRITE))
                    return static_cast<uint8_t*>(Mem);
            }
        }
        if (RegEnd <= Addr) break;
        Addr = RegEnd;
    }
    for (uintptr_t Probe = (Center & ~(Gran - 1u)); Probe >= Low + Gran;) {
        Probe -= Gran;
        MEMORY_BASIC_INFORMATION Mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(Probe), &Mbi, sizeof(Mbi)) == 0) break;
        if (Mbi.State == MEM_FREE) {
            const uintptr_t RegBase = reinterpret_cast<uintptr_t>(Mbi.BaseAddress);
            const uintptr_t RegEnd = RegBase + Mbi.RegionSize;
            const uintptr_t Cand = Probe & ~(Gran - 1u);
            if (Cand >= RegBase && Cand + Size <= RegEnd) {
                if (void* Mem = VirtualAlloc(reinterpret_cast<void*>(Cand), Size, MEM_COMMIT | MEM_RESERVE,
                                             PAGE_EXECUTE_READWRITE))
                    return static_cast<uint8_t*>(Mem);
            }
        }
        Probe = std::min(Probe, reinterpret_cast<uintptr_t>(Mbi.BaseAddress));
    }
    return nullptr;
#else
    if (!Anchor) {
        void* P = mmap(nullptr, Size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        return P == MAP_FAILED ? nullptr : static_cast<uint8_t*>(P);
    }
    const long PageSz = sysconf(_SC_PAGESIZE);
    const uintptr_t Page = PageSz > 0 ? uintptr_t(PageSz) : 4096u;
    const uintptr_t Center = reinterpret_cast<uintptr_t>(Anchor) & ~(Page - 1u);
    const uintptr_t Low = Center > uintptr_t(MaxNearDistance) ? (Center - uintptr_t(MaxNearDistance)) : 0x10000u;
    const uintptr_t High = Center + uintptr_t(MaxNearDistance);

    struct Range {
        uintptr_t Start, End;
    };
    std::vector<Range> Mapped;
    if (FILE* F = std::fopen("/proc/self/maps", "r")) {
        char Line[512];
        while (std::fgets(Line, sizeof(Line), F)) {
            unsigned long long A = 0, B = 0;
            if (std::sscanf(Line, "%llx-%llx", &A, &B) == 2) Mapped.push_back({uintptr_t(A), uintptr_t(B)});
        }
        std::fclose(F);
    }
    std::sort(Mapped.begin(), Mapped.end(), [](const Range& X, const Range& Y) { return X.Start < Y.Start; });

    auto TryMap = [&](uintptr_t Addr) -> uint8_t* {
        void* P = mmap(reinterpret_cast<void*>(Addr), Size, PROT_READ | PROT_WRITE | PROT_EXEC,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (P == MAP_FAILED) return nullptr;
        if (!WithinSearchWindow(P, Anchor)) {
            munmap(P, Size);
            return nullptr;
        }
        return static_cast<uint8_t*>(P);
    };

    uintptr_t Cursor = Low;
    for (const auto& R : Mapped) {
        if (R.End <= Cursor) continue;
        if (R.Start > Cursor) {
            const uintptr_t GapEnd = std::min(R.Start, High);
            if (GapEnd > Cursor && GapEnd - Cursor >= Size) {
                const uintptr_t Cand = (GapEnd > Center) ? Cursor : (GapEnd - Size);
                if (uint8_t* P = TryMap(Cand)) return P;
            }
        }
        Cursor = std::max(Cursor, R.End);
        if (Cursor >= High) break;
    }
    if (Cursor < High && High - Cursor >= Size) {
        if (uint8_t* P = TryMap(Cursor)) return P;
    }
    return nullptr;
#endif
}

uint8_t* AllocExecBytes(const void* NearTarget, size_t Bytes) {
    const size_t Aligned = (Bytes + 15u) & ~size_t(15u);
    for (auto& Slab : Slabs()) {
        if (Slab.Capacity - Slab.Used >= Aligned &&
            (!NearTarget || (WithinSearchWindow(Slab.Base + Slab.Used, NearTarget) &&
                             WithinSearchWindow(Slab.Base + Slab.Used + Aligned, NearTarget)))) {
            uint8_t* Ptr = Slab.Base + Slab.Used;
            Slab.Used += Aligned;
            return Ptr;
        }
    }
    uint8_t* Mem = AllocNearSlab(NearTarget, Aligned);
    if (!Mem) return nullptr;
    Slabs().push_back({Mem, std::max(SlabSize, (Aligned + 4095u) & ~size_t(4095u)), Aligned});
    return Mem;
}

bool WriteCodeBytes(uint8_t* Dst, const uint8_t* Src, size_t Len) {
#if defined(_WIN32)
    DWORD OldProt = 0;
    if (!VirtualProtect(Dst, Len, PAGE_EXECUTE_READWRITE, &OldProt)) return false;
    std::memcpy(Dst, Src, Len);
    DWORD Dummy = 0;
    VirtualProtect(Dst, Len, OldProt, &Dummy);
    FlushInstructionCache(GetCurrentProcess(), Dst, Len);
    return true;
#else
    const long PageSz = sysconf(_SC_PAGESIZE);
    const uintptr_t Page = PageSz > 0 ? uintptr_t(PageSz) : 4096u;
    const uintptr_t Begin = reinterpret_cast<uintptr_t>(Dst) & ~(Page - 1u);
    const uintptr_t End = (reinterpret_cast<uintptr_t>(Dst) + Len + Page - 1u) & ~(Page - 1u);
    if (mprotect(reinterpret_cast<void*>(Begin), End - Begin, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) return false;
    std::memcpy(Dst, Src, Len);
    __builtin___clear_cache(reinterpret_cast<char*>(Dst), reinterpret_cast<char*>(Dst + Len));
    mprotect(reinterpret_cast<void*>(Begin), End - Begin, PROT_READ | PROT_EXEC);
    return true;
#endif
}

void WriteAbsJump(std::vector<uint8_t>& Buf, const void* Target) {
    Buf.insert(Buf.end(), {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});
    const uint64_t Addr = reinterpret_cast<uintptr_t>(Target);
    const size_t Pos = Buf.size();
    Buf.resize(Pos + 8u);
    std::memcpy(Buf.data() + Pos, &Addr, 8u);
}

} // namespace SplatPortEngine::Runtime::Mods::TrampolineDetail
