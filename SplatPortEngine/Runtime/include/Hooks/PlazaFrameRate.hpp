#pragma once

#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameRevision.hpp"
#include "Hooks/StaffRollPages.hpp"
#include "Utils.hpp"

#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace SplatPortEngine::Runtime::Hooks {

struct SpeedKeeper {
    static constexpr double ForgiveLimit = 8.0;
    double Debt{0.0};

    bool Update(double ElapsedSteps, unsigned StepsDone) {
        Debt += ElapsedSteps - double(StepsDone);
        if (Debt > ForgiveLimit) Debt = 0.0;
        if (Debt < -1.0) Debt = -1.0;
        return Debt >= 1.0;
    }
};

inline int PlazaMode() {
    static const int Mode = [] {
        const char* V = std::getenv("RBREW_PLAZA_60FPS");
        if (!V || !*V) return 2;
        if (V[0] == '0') return 0;
        if (V[0] == '1') return 1;
        return 2;
    }();
    return Mode;
}

inline constexpr bool PlazaSkipHalfRate(uint32_t Function, uint32_t Lr, bool Enabled) {
    return Enabled && Function == Manifest::Globals::PlazaHalfRateFunction &&
           Lr == Manifest::Globals::PlazaHalfRateReturn;
}

inline std::atomic<bool> GPlazaRequested{false};
inline std::atomic<bool> GPlazaKeeperOwns{false};

inline void PlazaHalfRateHook(CPUState* Cpu, uint32_t Address, HostFunc Original) {
    if (PlazaSkipHalfRate(Address, Cpu->lr, PlazaMode() != 0)) {
        GPlazaRequested.store(true, std::memory_order_relaxed);
        return;
    }
    Original(Cpu);
}

inline void RegisterPlazaFrameRateHook() {
#if SPLATPORT_GAME_REVISION == 288
    if (PlazaMode() == 0) return;
    if (!SetGuestHook(Manifest::Globals::PlazaHalfRateFunction, &PlazaHalfRateHook)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "timing", "plaza frame regulator hook registration failed");
    } else {
        Utils::TraceLog(Utils::LogLevel::Info, "timing", "plaza frame regulator installed");
    }
#endif
}

inline void PlazaFrameRateUpdate(uint8_t* Mem, float WorkMs) {
    (void)WorkMs;
#if SPLATPORT_GAME_REVISION == 288
    if (PlazaMode() == 0 || !Mem) return;
    const uint32_t Manager = Read32(Mem, Manifest::Globals::RenderManager);
    if (!Manager || !MemoryAccessible(Mem, Manager + 0x304u, 4u)) return;
    if (PlazaMode() == 1 && GPlazaKeeperOwns.load(std::memory_order_relaxed)) {
        const uint32_t Flags = Read32(Mem, Manager + 0x304u);
        if (Flags & 1u) Write32(Mem, Manager + 0x304u, Flags & ~1u);
        GPlazaKeeperOwns.store(false, std::memory_order_relaxed);
    }
#else
    (void)Mem;
#endif
}

inline void SpeedKeeperUpdate(uint8_t* Mem, float FrameMs, uint32_t Flags, uint32_t SwapInterval) {
#if SPLATPORT_GAME_REVISION == 288
    if (PlazaMode() == 0 || !Mem || FrameMs <= 0.0f) return;
    const uint32_t Manager = Read32(Mem, Manifest::Globals::RenderManager);
    if (!Manager || !MemoryAccessible(Mem, Manager + 0x304u, 4u)) {
        GPlazaKeeperOwns.store(false, std::memory_order_relaxed);
        return;
    }
    const bool Owns = GPlazaKeeperOwns.load(std::memory_order_relaxed);
    if ((Flags & 1u) && !Owns) {
        GPlazaKeeperOwns.store(false, std::memory_order_relaxed);
        return;
    }
    static SpeedKeeper Keeper;
    const double StepMs = 1001.0 / 60.0 * double(SwapInterval > 1u ? SwapInterval : 1u);
    const bool EncodingCredits = StaffRollEncodeBurst(Mem);
    const bool Twice = Keeper.Update(double(FrameMs) / StepMs, (Flags & 1u) ? 2u : 1u) && !EncodingCredits;
    const uint32_t Now = Read32(Mem, Manager + 0x304u);
    if (Twice != bool(Now & 1u)) Write32(Mem, Manager + 0x304u, Twice ? (Now | 1u) : (Now & ~1u));
    GPlazaKeeperOwns.store(Twice, std::memory_order_relaxed);
#else
    (void)Mem;
    (void)FrameMs;
    (void)Flags;
    (void)SwapInterval;
#endif
}

} // namespace SplatPortEngine::Runtime::Hooks
