#include "Core/MemoryAccess.hpp"
#include "Core/Reservations.hpp"
#include "CpuState.hpp"
#include "Utils.hpp"

#include <atomic>
#include <mutex>
#include <unordered_set>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace SplatPortEngine::Runtime {

std::atomic<bool> StrictReservationsActive{false};
#if defined(_MSC_VER)
__declspec(thread) bool ThreadWriteObserved = false;
#else
thread_local bool ThreadWriteObserved = false;
#endif

namespace Detail {

constexpr uint32_t ReservationGranule = 32;
constexpr unsigned ReservationTableBits = 16;
static std::atomic<uint32_t> ReservationTable[1u << ReservationTableBits];
static thread_local WriteObserver CurrentWriteObserver{};

struct OverlayAccessRegistry {
    std::mutex Mutex;
    std::unordered_set<const uint8_t*> Arenas;
};

static OverlayAccessRegistry& GetOverlayRegistry() {
    static auto* Registry = new OverlayAccessRegistry;
    return *Registry;
}

static std::atomic<uint32_t>& ReservationCounter(const uint8_t* Mem, uint32_t Addr) {
    const uint32_t Arena = uint32_t(reinterpret_cast<uintptr_t>(Mem) >> 12) * 0x85EBCA6Bu;
    return ReservationTable[((Addr / ReservationGranule) ^ Arena) * 0x9E3779B1u >> (32 - ReservationTableBits)];
}

static bool CompareExchangeWord(uint8_t* Ptr, uint32_t Expected, uint32_t Desired) {
#if defined(_MSC_VER)
    return _InterlockedCompareExchange(reinterpret_cast<volatile long*>(Ptr), long(Desired), long(Expected)) ==
           long(Expected);
#else
    return __atomic_compare_exchange_n(reinterpret_cast<uint32_t*>(Ptr), &Expected, Desired, false, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST);
#endif
}

static void ObserveWrite(uint8_t* Mem, uint32_t Address, uint32_t Size) noexcept {
    if (CurrentWriteObserver.Callback && CurrentWriteObserver.Mem == Mem && Size) {
        CurrentWriteObserver.Callback(Address, Size, CurrentWriteObserver.User);
    }
}

static void InvalidateReservations(uint8_t* Mem, uint32_t Addr, uint32_t Size) {
    if (!Size) return;
    const uint32_t First = Addr & ~(ReservationGranule - 1u);
    const uint32_t Last = (Addr + Size - 1u) & ~(ReservationGranule - 1u);
    for (uint32_t Line = First;; Line += ReservationGranule) {
        ReservationCounter(Mem, Line).fetch_add(1);
        if (Line == Last) break;
    }
}

static const bool StrictInitFromEnv = [] {
    const std::string V = Utils::GetEnv("SPLATPORT_STRICT_RESERVATIONS");
    if (!V.empty() && V[0] != '0') StrictReservationsActive.store(true);
    return true;
}();

} // namespace Detail

bool OverlayAccessible(const uint8_t* Mem) {
    if (!Mem) return false;
    auto& Registry = Detail::GetOverlayRegistry();
    std::lock_guard Lock(Registry.Mutex);
    return Registry.Arenas.contains(Mem);
}

void SetOverlayAccess(uint8_t* Mem, bool Enabled) {
    if (!Mem) return;
    auto& Registry = Detail::GetOverlayRegistry();
    std::lock_guard Lock(Registry.Mutex);
    if (Enabled)
        Registry.Arenas.insert(Mem);
    else
        Registry.Arenas.erase(Mem);
}

WriteObserver SetWriteObserver(WriteObserver Observer) noexcept {
    const auto Previous = Detail::CurrentWriteObserver;
    Detail::CurrentWriteObserver = Observer;
    ThreadWriteObserved = Observer.Callback != nullptr;
    return Previous;
}

void WriteMemory(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
    if (!MemoryAccessible(Mem, Addr, Size)) return;
    Detail::ObserveWrite(Mem, Addr, Size);
    if (StrictReservationsActive.load(std::memory_order_relaxed)) Detail::InvalidateReservations(Mem, Addr, Size);
    switch (Size) {
    case 1: Store8Raw(Mem, Addr, *static_cast<const uint8_t*>(Bytes)); break;
    case 2: Store16Raw(Mem, Addr, *static_cast<const uint16_t*>(Bytes)); break;
    case 4: Store32Raw(Mem, Addr, *static_cast<const uint32_t*>(Bytes)); break;
    case 8: Store64Raw(Mem, Addr, *static_cast<const uint64_t*>(Bytes)); break;
    default: {
        const auto* Src = static_cast<const uint8_t*>(Bytes);
        for (uint32_t I = 0; I < Size; ++I) Store8Raw(Mem, Addr + I, Src[I]);
        break;
    }
    }
}

void SetStrictReservations(bool Enabled) {
    StrictReservationsActive.store(Enabled);
}

uint32_t LwarxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr) {
    Cpu->reservation_valid = false;
    if ((Addr & 3u) || !MemoryAccessible(Mem, Addr, 4)) {
        Utils::TraceLog(Utils::LogLevel::Error, "runtime", "invalid lwarx address=0x%08X", Addr);
        return 0;
    }
    const uint32_t Version = Detail::ReservationCounter(Mem, Addr).load();
    const uint32_t Raw = Load32Raw(Mem, Addr);
    Cpu->reservation_mem = Mem;
    Cpu->reservation_addr = Addr;
    Cpu->reservation_version = (uint64_t(Version) << 32) | Raw;
    Cpu->reservation_valid = true;
    return Bswap32(Raw);
}

void StwcxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr, uint32_t Value) {
    bool Success = false;
    if (Cpu->reservation_valid && Cpu->reservation_mem == Mem && Cpu->reservation_addr == Addr && !(Addr & 3u) &&
        MemoryAccessible(Mem, Addr, 4)) {
        uint32_t Version = static_cast<uint32_t>(Cpu->reservation_version >> 32);
        if (Detail::ReservationCounter(Mem, Addr).compare_exchange_strong(Version, Version + 1)) {
            Success = Detail::CompareExchangeWord(Mem + Addr, static_cast<uint32_t>(Cpu->reservation_version),
                                                  Bswap32(Value));
            if (Success) Detail::ObserveWrite(Mem, Addr, 4);
        }
    }
    Cpu->reservation_valid = false;
    Cpu->cr[0] = (Success ? 2u : 0u) | ((Cpu->xer >> 31) & 1u);
}

uint32_t Lwarx(CPUState* Cpu, uint32_t Addr) {
    return LwarxMem(Cpu, Cpu->mem, Addr);
}
void Stwcx(CPUState* Cpu, uint32_t Addr, uint32_t Value) {
    StwcxMem(Cpu, Cpu->mem, Addr, Value);
}

} // namespace SplatPortEngine::Runtime

extern "C" {

void SplatLogOobRead(uint32_t Width, uint32_t Addr) {
    SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "runtime", "OOB read%u addr=0x%08X",
                                     Width, Addr);
}

bool SplatOverlayAccessible(const uint8_t* Mem) {
    return SplatPortEngine::Runtime::OverlayAccessible(Mem);
}

bool SplatNeedCheckedWrite(void) {
#if defined(_WIN32)
    return SplatPortEngine::Runtime::ThreadWriteObserved ||
           SplatPortEngine::Runtime::StrictReservationsActive.load(std::memory_order_relaxed);
#else
    return SplatPortEngine::Runtime::StrictReservationsActive.load(std::memory_order_relaxed);
#endif
}

void SplatWriteMemory(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
    SplatPortEngine::Runtime::WriteMemory(Mem, Addr, Bytes, Size);
}

uint32_t SplatLwarxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr) {
    return SplatPortEngine::Runtime::LwarxMem(Cpu, Mem, Addr);
}

void SplatStwcxMem(CPUState* Cpu, uint8_t* Mem, uint32_t Addr, uint32_t Value) {
    SplatPortEngine::Runtime::StwcxMem(Cpu, Mem, Addr, Value);
}

} // extern "C"
