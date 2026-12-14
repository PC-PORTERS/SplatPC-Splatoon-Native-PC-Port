#include "Cafe/Vpad/VpadDetail.hpp"
#include "Core/ControlDefaults.hpp"
#include "Hooks/CameraAutoPitch.hpp"
#include "Hooks/MouseCamera.hpp"
#include "Utils.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <utility>

namespace SplatPortEngine::Runtime::Cafe::VpadDetail {

struct Mat3 {
    float M[3][3]{};
};

struct VirtualMotion {
    Mat3 Base{{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
    float Yaw{0.0f};
    float Pitch{0.0f};
    float Angle[3]{};
    uint64_t LastNs{0};
};

static constexpr float YawRate = 240.0f;
static constexpr float PitchRate = 150.0f;
static constexpr float PitchLimit = 80.0f;

static std::mutex MotionLock;
static VirtualMotion MotionState;
static float MouseYaw = 0.0f;
static float MousePitch = 0.0f;

static Mat3 MatMul(const Mat3& A, const Mat3& B) {
    Mat3 R{};
    for (int I = 0; I < 3; ++I) {
        for (int J = 0; J < 3; ++J) {
            for (int K = 0; K < 3; ++K) R.M[I][J] += A.M[I][K] * B.M[K][J];
        }
    }
    return R;
}

static Mat3 RotationX(float Radians) {
    const float C = std::cos(Radians);
    const float S = std::sin(Radians);
    return {{{1.0f, 0.0f, 0.0f}, {0.0f, C, -S}, {0.0f, S, C}}};
}

static Mat3 RotationY(float Radians) {
    const float C = std::cos(Radians);
    const float S = std::sin(Radians);
    return {{{C, 0.0f, S}, {0.0f, 1.0f, 0.0f}, {-S, 0.0f, C}}};
}

// Rest pitch applied after VPADSetGyroDirection so the plaza camera sits behind the player instead of top-down.
static float RestPitch() {
    static const float Value = [] {
        constexpr float DefaultPitch = -24.5f;
        const std::string Env = Utils::GetEnv("SPLATPORT_GYRO_REST_PITCH");
        if (Env.empty()) return DefaultPitch;
        char* End = nullptr;
        const float Parsed = std::strtof(Env.c_str(), &End);
        return (End && !*End && Parsed >= -80.0f && Parsed <= 80.0f) ? Parsed : DefaultPitch;
    }();
    return Value;
}

void ApplyMotionPolicy(uint8_t* Mem) {
    static auto LastPolicy = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    const auto Now = std::chrono::steady_clock::now();
    if (Now - LastPolicy > std::chrono::milliseconds(100)) {
        LastPolicy = Now;
        ControlDefaults::ApplyLiveControls(Mem);
    }
}

void AccumulateMouseMotion(float DeltaYaw, float DeltaPitch) {
    std::lock_guard Lock(MotionLock);
    MouseYaw += DeltaYaw;
    MousePitch += DeltaPitch;
}

void ResetMouseMotion() {
    std::lock_guard Lock(MotionLock);
    MouseYaw = 0.0f;
    MousePitch = 0.0f;
    Hooks::MouseYawQueue().Take();
    Hooks::MousePitchQueue().Take();
}

void UpdateVpadMotion(uint8_t* Mem, uint32_t Buf, float Rx, float Ry, float Dt, const float* PhysGyro,
                      const float* /*PhysAccel*/) {
    std::lock_guard Lock(MotionLock);
    VirtualMotion& V = MotionState;

    static const bool StickYaw = Utils::GetEnvFlag("SPLATPORT_STICK_GYRO_YAW");
    static const bool StickPitchWithGyro = Utils::GetEnvFlag("SPLATPORT_STICK_GYRO_PITCH");
    static const bool InvertYaw = Utils::GetEnvFlag("SPLATPORT_GYRO_INVERT_YAW");

    const bool UseGyro = PhysGyro && Settings::GGyro.load(std::memory_order_relaxed);
    if (MousePitch != 0.0f || std::fabs(Ry) > 0.05f || (UseGyro && std::fabs(PhysGyro[0]) > 0.02f)) {
        Hooks::CameraAutoPitch::NoteVerticalInput();
    }
    float CurrentYawRate = StickYaw ? -Rx * std::fabs(Rx) * YawRate : 0.0f;
    float CurrentPitchRate = (UseGyro && !StickPitchWithGyro) ? 0.0f : -Ry * std::fabs(Ry) * PitchRate;

    // Prefer direct camera angle injection when active; fall back to virtual GamePad rotation otherwise.
    if (Hooks::MouseYawQueue().Offer(MouseYaw)) MouseYaw = 0.0f;
    if (Hooks::MousePitchQueue().Offer(MousePitch)) MousePitch = 0.0f;
    if (Dt > 0.0f && (MouseYaw != 0.0f || MousePitch != 0.0f)) {
        CurrentYawRate += MouseYaw / Dt;
        CurrentPitchRate += MousePitch / Dt;
        MouseYaw = 0.0f;
        MousePitch = 0.0f;
    }

    if (UseGyro) {
        constexpr float GyroDeadzone = 0.02f;
        const float Scale = Settings::GGyroScale.load(std::memory_order_relaxed);
        auto Rate = [&](float Radians) {
            return std::fabs(Radians) < GyroDeadzone ? 0.0f : Utils::RadToDeg(Radians) * Scale;
        };
        const bool InvertPitch = Settings::GGyroInvertPitch.load(std::memory_order_relaxed);
        CurrentPitchRate += InvertPitch ? Rate(PhysGyro[0]) : -Rate(PhysGyro[0]);
        CurrentYawRate += InvertYaw ? -Rate(PhysGyro[1]) : Rate(PhysGyro[1]);
    }

    V.Yaw = std::fmod(V.Yaw + CurrentYawRate * Dt, 360.0f);
    const float ClampedPitch = std::clamp(V.Pitch + CurrentPitchRate * Dt, -PitchLimit, PitchLimit);
    const float AppliedPitchRate = Dt > 0.0f ? (ClampedPitch - V.Pitch) / Dt : 0.0f;
    V.Pitch = ClampedPitch;

    const Mat3 Yawed = MatMul(RotationY(Utils::DegToRad(V.Yaw)), V.Base);
    const Mat3 Rot = MatMul(Yawed, RotationX(Utils::DegToRad(V.Pitch)));

    float WorldRate[3]{};
    for (int I = 0; I < 3; ++I) WorldRate[I] = Yawed.M[I][0] * AppliedPitchRate + (I == 1 ? CurrentYawRate : 0.0f);

    float Gyro[3]{};
    float Gravity[3]{};
    for (int Axis = 0; Axis < 3; ++Axis) {
        Gyro[Axis] =
            (Rot.M[0][Axis] * WorldRate[0] + Rot.M[1][Axis] * WorldRate[1] + Rot.M[2][Axis] * WorldRate[2]) / 360.0f;
        Gravity[Axis] = -Rot.M[1][Axis];
        V.Angle[Axis] += Gyro[Axis] * Dt;
    }

    for (uint32_t Axis = 0; Axis < 3u; ++Axis) {
        WriteF32(Mem, Buf + 0x1Cu + 4u * Axis, Gravity[Axis]);
        WriteF32(Mem, Buf + 0x38u + 4u * Axis, Gyro[Axis]);
        WriteF32(Mem, Buf + 0x44u + 4u * Axis, V.Angle[Axis]);
        for (uint32_t Component = 0; Component < 3u; ++Component) {
            WriteF32(Mem, Buf + VpadDirectionOffset + 12u * Axis + 4u * Component, Rot.M[Component][Axis]);
        }
    }

    WriteF32(Mem, Buf + 0x28u, 1.0f);
    WriteF32(Mem, Buf + VpadAccXyOffset, 1.0f);
}

float MeasureMotionSeconds() {
    const uint64_t Now = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
    std::lock_guard Lock(MotionLock);
    const uint64_t Last = std::exchange(MotionState.LastNs, Now);
    return Last ? std::fmin(0.1f, static_cast<float>(Now - Last) * 1e-9f) : 0.0f;
}

void VPADSetGyroDirection(CPUState* Cpu) {
    const uint32_t Dir = Arg(Cpu, 1);
    if (!Dir || !MemoryAccessible(Cpu->mem, Dir, 36u)) return;

    std::lock_guard Lock(MotionLock);
    for (uint32_t Axis = 0; Axis < 3u; ++Axis) {
        for (uint32_t Component = 0; Component < 3u; ++Component) {
            MotionState.Base.M[Component][Axis] =
                static_cast<float>(ReadF32(Cpu->mem, Dir + 12u * Axis + 4u * Component));
        }
    }
    MotionState.Yaw = 0.0f;
    MotionState.Pitch = RestPitch();
    Hooks::MousePitchAim().Reset();
    Hooks::CameraAutoPitch::NoteReset();
}

} // namespace SplatPortEngine::Runtime::Cafe::VpadDetail
