// CameraAutoPitch.hpp - suppresses Splatoon's automatic downward camera tilt
// while moving when no vertical aim input or Y-button recenter is active.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

namespace SplatPortEngine::Runtime::Hooks::CameraAutoPitch {

inline constexpr uint32_t CameraAimOffset = 0xFCu;        // normalized vertical aim, -1..1
inline constexpr uint32_t CameraStickPitchOffset = 0xE0u; // stick-mode vertical pitch angle

namespace Detail {

inline std::atomic<uint32_t> ManualFrames{0};
inline std::atomic<uint32_t> ResetFrames{0};

} // namespace Detail

inline void NoteVerticalInput() {
    Detail::ManualFrames.store(2u, std::memory_order_relaxed);
}

inline void NoteReset() {
    Detail::ResetFrames.store(24u, std::memory_order_relaxed);
}

inline bool IsInputOrResetActive() {
    return Detail::ManualFrames.load(std::memory_order_relaxed) > 0u ||
           Detail::ResetFrames.load(std::memory_order_relaxed) > 0u;
}

inline bool ConsumeFrameAllow() {
    bool Allowed = false;
    uint32_t M = Detail::ManualFrames.load(std::memory_order_relaxed);
    while (M > 0u && !Detail::ManualFrames.compare_exchange_weak(M, M - 1u, std::memory_order_relaxed)) {}
    if (M > 0u) Allowed = true;
    uint32_t R = Detail::ResetFrames.load(std::memory_order_relaxed);
    while (R > 0u && !Detail::ResetFrames.compare_exchange_weak(R, R - 1u, std::memory_order_relaxed)) {}
    if (R > 0u) Allowed = true;
    return Allowed;
}

// Clamps gyro target pitch passed to 02662044 so GamePlayerBehindCamera
// does not pull camera+0xFC downward during L_026648FC when auto-pitch is disabled.
inline float FilterGyroTarget(float CurrentAim, float TargetAim, bool Enabled, bool AllowChange) {
    if (Enabled && !AllowChange && std::isfinite(CurrentAim) && std::isfinite(TargetAim) && TargetAim < CurrentAim) {
        return CurrentAim;
    }
    return TargetAim;
}

class AutoPitchGuard {
public:
    struct PostResult {
        bool RestoreAim{false};
        float Aim{0.0f};
        bool RestoreStick{false};
        float Stick{0.0f};
    };

    PostResult PostUpdate(uint32_t Camera, float AimBefore, float AimAfter, float StickBefore, float StickAfter,
                          bool Enabled, bool AllowChange) {
        if (Camera != Camera_) {
            Camera_ = Camera;
            return {};
        }
        if (!Enabled || AllowChange) return {};

        PostResult Res{};
        // Restore gradual automatic downward pulls only; large instantaneous jumps
        // belong to cutscenes, respawns, or camera state resets.
        if (std::isfinite(AimBefore) && std::isfinite(AimAfter) && AimAfter < AimBefore &&
            (AimBefore - AimAfter) <= 0.35f) {
            Res.RestoreAim = true;
            Res.Aim = AimBefore;
        }
        if (std::isfinite(StickBefore) && std::isfinite(StickAfter) && StickAfter < StickBefore &&
            (StickBefore - StickAfter) <= 15.0f) {
            Res.RestoreStick = true;
            Res.Stick = StickBefore;
        }
        return Res;
    }

    void Reset() { Camera_ = 0u; }

private:
    uint32_t Camera_{0u};
};

} // namespace SplatPortEngine::Runtime::Hooks::CameraAutoPitch
