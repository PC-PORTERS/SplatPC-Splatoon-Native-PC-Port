#include "Core/MemoryArena.hpp"
#include "Core/Reservations.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"

#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace SplatPortEngine::Runtime {

uint8_t* AllocateGuestArena(size_t Size) {
#if defined(_WIN32)
    return static_cast<uint8_t*>(
        VirtualAlloc(nullptr, Size, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE));
#else
    void* Ptr = mmap(nullptr, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Ptr == MAP_FAILED) return nullptr;
#ifdef MADV_DONTDUMP
    madvise(Ptr, Size, MADV_DONTDUMP);
#endif
    return static_cast<uint8_t*>(Ptr);
#endif
}

void FreeGuestArena(uint8_t* Ptr, size_t Size) {
    if (!Ptr) return;
    SetOverlayAccess(Ptr, false);
#if defined(_WIN32)
    (void)Size;
    VirtualFree(Ptr, 0, MEM_RELEASE);
#else
    munmap(Ptr, Size);
#endif
}

HostFunc* AllocateDispatchTable(size_t Entries) {
    if (!Entries) return nullptr;
    const size_t Bytes = Entries * sizeof(HostFunc);
#if defined(_WIN32)
    return static_cast<HostFunc*>(VirtualAlloc(nullptr, Bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#else
    void* Ptr = mmap(nullptr, Bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Ptr == MAP_FAILED) return nullptr;
#ifdef MADV_DONTDUMP
    madvise(Ptr, Bytes, MADV_DONTDUMP);
#endif
    return static_cast<HostFunc*>(Ptr);
#endif
}

void FreeDispatchTable(HostFunc* Table, size_t Entries) {
    if (!Table) return;
#if defined(_WIN32)
    (void)Entries;
    VirtualFree(Table, 0, MEM_RELEASE);
#else
    munmap(Table, Entries * sizeof(HostFunc));
#endif
}

bool MapOverlayArena(void* User, uint32_t Base, uint32_t Size, bool Enable) {
    if (!User || Base != Common::MemoryLayout::OverlayBase || Size != Common::MemoryLayout::OverlaySize) {
        return false;
    }
    auto& Mapping = *static_cast<OverlayHostMapping*>(User);
    SetOverlayAccess(Mapping.Arena, Enable);
    if (Enable) Utils::TraceLog(Utils::LogLevel::Info, "mem", "OverlayArena mapped: base=%08X size=%08X", Base, Size);
    return true;
}

} // namespace SplatPortEngine::Runtime
