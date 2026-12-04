#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <limits>
#include <stdexcept>

#if defined(_MSC_VER) && defined(_M_X64)
#include <intrin.h>
#endif

namespace SplatPortEngine::Runtime::Cafe {

namespace CoreInitDetail {

bool GuestRange(const CPUState* Cpu, uint32_t Address, uint64_t Size) {
    return Cpu && Cpu->mem && uint64_t(Address) + Size <= Cpu->guest_memory_size &&
           MemoryAccessible(Cpu->mem, Address, Size);
}

void RequireGuestRange(const CPUState* Cpu, uint32_t Address, uint64_t Size) {
    if (!GuestRange(Cpu, Address, Size)) throw std::runtime_error("Guest buffer is outside accessible memory");
}

const char* GuestCString(const CPUState* Cpu, uint32_t Address) {
    if (!Address || !Cpu || !Cpu->mem) throw std::runtime_error("Guest string is null");
    for (uint64_t Cursor = Address; Cursor < Cpu->guest_memory_size; ++Cursor) {
        if (!MemoryAccessible(Cpu->mem, static_cast<uint32_t>(Cursor), 1)) break;
        if (Cpu->mem[Cursor] == 0) return reinterpret_cast<const char*>(Cpu->mem + Address);
    }
    throw std::runtime_error("Guest string is unterminated or outside accessible memory");
}

void InitializeThreadGqrs(CPUState* Cpu) {
    if (!Cpu) return;
    Cpu->gqr[2] = (4u << 16) | 4u;
    Cpu->gqr[3] = (5u << 16) | 5u;
    Cpu->gqr[4] = (6u << 16) | 6u;
    Cpu->gqr[5] = (7u << 16) | 7u;
}

void CaptureGuestChain(const CPUState* Cpu, uint32_t* Out, int Count) {
    if (!Cpu || Count <= 0) return;
    Out[0] = Cpu->lr;
    uint32_t Frame = Cpu->r[1];
    for (int I = 1; I < Count; ++I) {
        Out[I] = 0;
        if (!Frame || !MemoryAccessible(Cpu->mem, Frame, 4u)) continue;
        Frame = Read32(Cpu->mem, Frame);
        if (Frame && MemoryAccessible(Cpu->mem, Frame + 4u, 4u)) Out[I] = Read32(Cpu->mem, Frame + 4u);
    }
}

std::chrono::steady_clock::time_point TimeoutDeadline(uint64_t Ticks, uint64_t ClockHz,
                                                      std::chrono::steady_clock::time_point Origin) {
    if (!ClockHz) return Origin;
    const uint64_t MaxNs = static_cast<uint64_t>((std::chrono::steady_clock::duration::max)().count());
#if defined(__SIZEOF_INT128__)
    const unsigned __int128 Whole = (static_cast<unsigned __int128>(Ticks) * NanosPerSecond) / ClockHz;
    const uint64_t Clamped = Whole > MaxNs ? MaxNs : static_cast<uint64_t>(Whole);
#elif defined(_MSC_VER) && defined(_M_X64)
    uint64_t High = 0;
    const uint64_t Low = _umul128(Ticks, NanosPerSecond, &High);
    uint64_t Clamped = MaxNs;
    if (High < ClockHz) {
        uint64_t Rem = 0;
        const uint64_t Quot = _udiv128(High, Low, ClockHz, &Rem);
        Clamped = Quot > MaxNs ? MaxNs : Quot;
    }
#else
    const uint64_t Q = Ticks / ClockHz;
    const uint64_t R = Ticks % ClockHz;
    uint64_t Clamped = MaxNs;
    if (Q <= MaxNs / NanosPerSecond) {
        const uint64_t Base = Q * NanosPerSecond;
        const uint64_t RemNs = (R * NanosPerSecond) / ClockHz;
        Clamped = (RemNs > MaxNs - Base) ? MaxNs : Base + RemNs;
    }
#endif
    return Origin + std::chrono::nanoseconds(Clamped);
}

} // namespace CoreInitDetail

void RegisterCoreInit(CPUState* Cpu) {
    CoreInitDetail::RegisterMiscTime(Cpu);
    CoreInitDetail::RegisterMiscAtomic(Cpu);
    CoreInitDetail::RegisterMiscSystem(Cpu);
    CoreInitDetail::RegisterThreads(Cpu);
    CoreInitDetail::RegisterSync(Cpu);
    CoreInitDetail::RegisterAlarms(Cpu);
    CoreInitDetail::RegisterMemory(Cpu);
    CoreInitDetail::RegisterFs(Cpu);
    CoreInitDetail::RegisterOverlay(Cpu);
    CoreInitDetail::RegisterSharedData(Cpu);
}

} // namespace SplatPortEngine::Runtime::Cafe
