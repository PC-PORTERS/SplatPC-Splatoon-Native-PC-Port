#pragma once

#include "Core/RuntimeApi.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>

namespace SplatPortEngine::Runtime::Cafe {

// Wii U Espresso CPU / bus / PowerPC time-base clock hierarchy (248.625 MHz bus -> 1.243125 GHz CPU, 62.15625 MHz TB).
inline constexpr uint32_t BusClock = 248'625'000u;
inline constexpr uint32_t CoreClock = BusClock * 5u;
inline constexpr uint32_t TimerClock = BusClock / 4u;

inline constexpr uint64_t MicrosPerSecond = 1'000'000ull;
inline constexpr uint64_t NanosPerSecond = 1'000'000'000ull;

inline uint64_t TicksToMicros(uint64_t Ticks) {
    return (Ticks / TimerClock) * MicrosPerSecond + (Ticks % TimerClock) * MicrosPerSecond / TimerClock;
}

inline uint64_t TicksToNanos(uint64_t Ticks) {
    return (Ticks / TimerClock) * NanosPerSecond + (Ticks % TimerClock) * NanosPerSecond / TimerClock;
}

inline const auto BootTime = std::chrono::steady_clock::now();

inline uint64_t SystemTicks() {
    const auto Us =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - BootTime).count();
    return static_cast<uint64_t>(Us) * TimerClock / MicrosPerSecond;
}

inline std::atomic<uint32_t> MainThreadCore{1};
inline thread_local std::atomic<uint32_t>* ThreadCoreSlot{nullptr};
inline thread_local uint32_t SystemThreadId{0};

inline uint32_t CurrentCore() {
    return ThreadCoreSlot ? ThreadCoreSlot->load() : MainThreadCore.load();
}

inline void OsRegister(CPUState* Cpu, uint32_t Addr, HostFunc Fn) {
    RegisterFunc(Cpu, Addr, Fn);
}

inline void StubFn(CPUState* Cpu) {
    (void)Cpu;
}

inline uint32_t Arg(const CPUState* Cpu, unsigned Index) {
    return Cpu->r[3u + Index];
}
inline uint32_t& Ret(CPUState* Cpu) {
    return Cpu->r[3];
}
inline uint32_t& RetLo(CPUState* Cpu) {
    return Cpu->r[4];
}

using OsRegisterFn = void (*)(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe
