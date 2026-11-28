#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <immintrin.h>
#include <timeapi.h>
#include <windows.h>
#if defined(_MSC_VER)
#pragma comment(lib, "winmm.lib")
#endif
#elif defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

namespace SplatPortEngine::Runtime {

#if defined(_WIN32)
namespace TimingDetail {
struct GlobalTimerPeriod {
    GlobalTimerPeriod() { timeBeginPeriod(1); }
    ~GlobalTimerPeriod() { timeEndPeriod(1); }
};
inline GlobalTimerPeriod GlobalPeriod;

struct WaitTimer {
    HANDLE Handle = CreateWaitableTimerExW(nullptr, nullptr, 0x2, TIMER_MODIFY_STATE | SYNCHRONIZE);
    WaitTimer() = default;
    WaitTimer(const WaitTimer&) = delete;
    ~WaitTimer() {
        if (Handle) CloseHandle(Handle);
    }
};
} // namespace TimingDetail
#endif

inline void SpinPause() {
#if defined(_WIN32) || defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
    _mm_pause();
#elif defined(_M_ARM64)
    __yield();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield" ::: "memory");
#endif
}

inline void HostSleepUntil(std::chrono::steady_clock::time_point Deadline) {
    constexpr auto SpinMargin = std::chrono::microseconds(250);
#if defined(_WIN32)
    thread_local TimingDetail::WaitTimer Timer;
    if (Timer.Handle) {
        for (auto Now = std::chrono::steady_clock::now(); Deadline - Now > SpinMargin;
             Now = std::chrono::steady_clock::now()) {
            const auto Ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Deadline - Now - SpinMargin).count();
            LARGE_INTEGER Due{};
            Due.QuadPart = -((Ns + 99) / 100);
            if (!SetWaitableTimer(Timer.Handle, &Due, 0, nullptr, nullptr, FALSE) ||
                WaitForSingleObject(Timer.Handle, INFINITE) != WAIT_OBJECT_0) {
                break;
            }
        }
    } else
#endif
        if (Deadline - std::chrono::steady_clock::now() > SpinMargin) {
        std::this_thread::sleep_until(Deadline - SpinMargin);
    }
    while (std::chrono::steady_clock::now() < Deadline) SpinPause();
}

inline void HostSleepFor(uint64_t Microseconds) {
    HostSleepUntil(std::chrono::steady_clock::now() + std::chrono::microseconds(Microseconds));
}

inline std::chrono::microseconds HostSpinCap() {
    static const std::chrono::microseconds Cap = [] {
        constexpr auto Full = std::chrono::microseconds::max();
        const char* Env = std::getenv("SPLATPORT_HOST_SPIN");
        if (!Env || !*Env) Env = std::getenv("RBREW_HOST_SPIN");
        if (Env && *Env) {
            return std::strcmp(Env, "full") == 0 ? Full : std::chrono::microseconds(std::strtoull(Env, nullptr, 10));
        }
        unsigned Cpus = 0;
#if defined(_WIN32)
        DWORD_PTR Process = 0, System = 0;
        if (GetProcessAffinityMask(GetCurrentProcess(), &Process, &System)) {
            for (; Process; Process &= Process - 1) ++Cpus;
        }
#endif
        if (!Cpus) Cpus = std::thread::hardware_concurrency();
        return Cpus >= 8 ? Full : std::chrono::microseconds(50);
    }();
    return Cap;
}

inline std::chrono::microseconds HostSpinBudget(std::chrono::microseconds Full) {
    return std::min(Full, HostSpinCap());
}

inline void ConfigureGameProcess() {
#if defined(_WIN32)
    const HANDLE Process = GetCurrentProcess();
    SetPriorityClass(Process, HIGH_PRIORITY_CLASS);
#endif
}

} // namespace SplatPortEngine::Runtime
