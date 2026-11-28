#include "Hooks/Hooks.hpp"
#include "Hooks/CameraNanGuard.hpp"
#include "Hooks/MouseCamera.hpp"
#include "Hooks/PlazaFrameRate.hpp"
#include "Hooks/PlayerNanGuard.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/RuntimeApi.hpp"
#include "GameRevision.hpp"
#include "Utils.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <cstdlib>

namespace SplatPortEngine::Runtime::Hooks {

AngleQueue& MouseYawQueue() {
    static AngleQueue Q;
    return Q;
}
AngleQueue& MousePitchQueue() {
    static AngleQueue Q;
    return Q;
}
PitchAim& MousePitchAim() {
    static PitchAim A;
    return A;
}

void SetCameraFollowRate(uint8_t* Mem, bool MouseAims) {
#if SPLATPORT_GAME_REVISION == 288
    constexpr uint32_t RateAddr = 0x100E9C14u;
    constexpr float Original = 0.03f, MouseRate = 0.0003f;
    static int State = -1;
    if (!Mem || State == int(MouseAims)) return;
    const float Current = float(ReadF32(Mem, RateAddr));
    if (Current == Original || Current == MouseRate) WriteF32(Mem, RateAddr, MouseAims ? MouseRate : Original);
    State = int(MouseAims);
#else
    (void)Mem;
    (void)MouseAims;
#endif
}

bool StaffRollEncodeBurst(uint8_t* Mem) {
    static EncodeBurst Burst;
    const bool Encoded = GStaffRollEncodeSeen.exchange(false, std::memory_order_relaxed);
    return Burst.Update(Encoded, ControlDefaults::ActiveSceneType(Mem) == StaffRollSceneKind);
}

void InstallPlazaFrameRateHook() {
    RegisterPlazaFrameRateHook();
}

#if SPLATPORT_GAME_REVISION == 288
namespace CameraDetail {

struct GuestWords {
    uint8_t* Mem;
    uint32_t Read32(uint32_t A) const { return SplatPortEngine::Runtime::Read32(Mem, A); }
    void Write32(uint32_t A, uint32_t V) const { SplatPortEngine::Runtime::Write32(Mem, A, V); }
};

constexpr double CameraPerMouse = 8.0 / 3.0;
constexpr double CameraTurn = Utils::DegToRad(CameraPerMouse);
constexpr float AimPerMouseDeg = float(CameraPerMouse / 67.5);
constexpr uint32_t GyroYawFilterAddr = 0x02661878u;
constexpr uint32_t GyroPitchRateAddr = 0x02662044u;
constexpr uint32_t CameraUpdateAddr = 0x02668434u;
constexpr uint32_t PlayerUpdateAddr = 0x0264FF04u;
constexpr uint32_t FrameStepAddr = 0x0265BE4Cu;

static void GyroYawFilter(CPUState* Cpu, uint32_t, HostFunc Original) {
    Original(Cpu);
    Cpu->f[1] += double(MouseYawQueue().Take()) * CameraTurn;
}

static void GyroPitchRate(CPUState* Cpu, uint32_t, HostFunc Original) {
    const uint32_t Camera = Cpu->r[3];
    const float Target = float(Cpu->f[1]);
    const float Moved = MousePitchAim().Move(Target, -MousePitchQueue().Take() * AimPerMouseDeg);
    if (Moved != 0.0f) {
        const float Aim = float(ReadF32(Cpu->mem, Camera + 0xFCu));
        WriteF32(Cpu->mem, Camera + 0xFCu, std::clamp(Aim + Moved, -1.0f, 1.0f));
    }
    Cpu->f[1] = Cpu->f[16] = Target + MousePitchAim().Share();
    Original(Cpu);
}

static void CameraUpdateGuard(CPUState* Cpu, uint32_t, HostFunc Original) {
    static CameraNanGuard Guard;
    Original(Cpu);
    GuestWords Words{Cpu->mem};
    if (const uint32_t Repaired = Guard.Update(Words, Cpu->r[3])) {
        Utils::TraceLog(Utils::LogLevel::Warning, "camera", "camera %08x: %u non-finite fields repaired", Cpu->r[3],
                        Repaired);
    }
}

static void FrameStepGuard(CPUState* Cpu, uint32_t, HostFunc Original) {
    GuestWords Words{Cpu->mem};
    if (CheckAnimationFrame(Words, Cpu->r[3]) != FrameCheckResult::Skip) Original(Cpu);
}

static void PlayerUpdateGuard(CPUState* Cpu, uint32_t, HostFunc Original) {
    static PlayerNanGuard Guard;
    const uint32_t Player = Cpu->r[3];
    if (Read32(Cpu->mem, Player + 4u) != PlayerVtable) {
        Original(Cpu);
        return;
    }
    Original(Cpu);
    GuestWords Words{Cpu->mem};
    if (const uint32_t Repaired = Guard.Update(Words, Player)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "player", "player %08x: %u non-finite fields repaired", Player,
                        Repaired);
    }
}

} // namespace CameraDetail
#endif

void InstallCameraStabilityHooks() {
#if SPLATPORT_GAME_REVISION == 288
    if (!SetGuestHook(CameraDetail::GyroYawFilterAddr, &CameraDetail::GyroYawFilter) ||
        !SetGuestHook(CameraDetail::GyroPitchRateAddr, &CameraDetail::GyroPitchRate)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "mouse", "could not register mouse camera hooks");
    }
    if (!SetGuestHook(CameraDetail::CameraUpdateAddr, &CameraDetail::CameraUpdateGuard)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "camera", "could not register camera NaN guard");
    }
    if (!SetGuestHook(CameraDetail::PlayerUpdateAddr, &CameraDetail::PlayerUpdateGuard) ||
        !SetGuestHook(CameraDetail::FrameStepAddr, &CameraDetail::FrameStepGuard)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "player", "could not register player NaN guard");
    }
#endif
}

} // namespace SplatPortEngine::Runtime::Hooks
