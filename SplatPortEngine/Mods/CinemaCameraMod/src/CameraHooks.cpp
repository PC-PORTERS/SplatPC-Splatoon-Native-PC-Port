#include "CameraHooks.hpp"
#include "CameraState.hpp"
#include "CameraTransforms.hpp"
#include "GuestMemory.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace SplatPortEngine::Mods::CinemaCamera {

// Game camera LookAt / FOV hook addresses (Splatoon v288 / older revision fallback).
static constexpr uint32_t AddrLookAtCamera = 0x0281ADB4u;
static constexpr uint32_t AddrLookAtCamera288 = 0x028E6D2Cu;
static constexpr uint32_t AddrSetCameraFov = 0x0200F24Cu;

// sead::LookAtCamera vector fields (pos +0x34, at +0x40, up +0x4C) and FovField -> Eye offset (-0xCC).
static constexpr uint32_t CamPosOffset = 0x34u;
static constexpr uint32_t CamAtOffset = 0x40u;
static constexpr uint32_t CamUpOffset = 0x4Cu;
static constexpr uint32_t EyeFromFovOffset = 0xCCu;

SPLAT_DEFINE_GUEST_HOOK(LookAtCameraHook)
SPLAT_DEFINE_GUEST_HOOK(LookAtCamera288Hook)
SPLAT_DEFINE_GUEST_HOOK(FovHook)

static bool ShouldLogCameraDebug() {
    static const bool Enabled = [] {
        const std::string V = Utils::GetEnv("SPLATPORT_WEATHER_LOG");
        return !V.empty() && V[0] != '0';
    }();
    return Enabled;
}

static void HandleLookAtCamera(CPUState* Cpu, SplatModGuestOrig OrigFn) {
    const uint32_t Field = State().FovField.load(std::memory_order_relaxed);
    const uint32_t Cam = Cpu->r[3];
    uint8_t* Mem = Cpu->mem;
    float Saved[9]{};
    bool Moved = false;
    bool MainCamera = false;

    if (!Field) {
        std::lock_guard Lock(State().ViewMutex);
        State().MainCameras = {};
    }

    if (Field && Cam >= HeapBase && Cam < HeapEnd - 0x60u) {
        const uint32_t Eye = Field - EyeFromFovOffset;
        float Pos[3]{};
        float At[3]{};
        for (int I = 0; I < 3; ++I) {
            Pos[I] = ReadGuestF32(Mem, Cam + CamPosOffset + 4u * uint32_t(I));
            At[I] = ReadGuestF32(Mem, Cam + CamAtOffset + 4u * uint32_t(I));
        }

        const bool AtPlayerEye = std::abs(Pos[0] - ReadGuestF32(Mem, Eye)) < 0.01f &&
                                 std::abs(Pos[1] - ReadGuestF32(Mem, Eye + 4u)) < 0.01f &&
                                 std::abs(Pos[2] - ReadGuestF32(Mem, Eye + 8u)) < 0.01f;
        {
            std::lock_guard Lock(State().ViewMutex);
            MainCamera = State().MainCameras.Matches(Field, Cam, AtPlayerEye);
        }

        if (ShouldLogCameraDebug()) {
            static uint64_t LoggedFrame = ~0ull;
            static unsigned Calls = 0;
            const uint64_t Now = State().ViewClock.load(std::memory_order_relaxed);
            if (LoggedFrame == ~0ull || Now - LoggedFrame >= 120u) {
                LoggedFrame = Now;
                Calls = 0;
            }
            if (Now == LoggedFrame && Calls++ < 8u && GetHost() && GetHost()->log) {
                GetHost()->log(
                    SPLATMOD_LOG_DEBUG, "camera", "match frame %llu camera %08x main %d delta %.3f %.3f %.3f",
                    static_cast<unsigned long long>(Now), Cam, int(MainCamera), Pos[0] - ReadGuestF32(Mem, Eye),
                    Pos[1] - ReadGuestF32(Mem, Eye + 4u), Pos[2] - ReadGuestF32(Mem, Eye + 8u));
            }
        }

        if (MainCamera) {
            // Restore after OrigFn because the game derives next frame's camera from these fields.
            for (int I = 0; I < 9; ++I) Saved[I] = ReadGuestF32(Mem, Cam + CamPosOffset + 4u * uint32_t(I));

            const float Dx = At[0] - Pos[0];
            const float Dy = At[1] - Pos[1];
            const float Dz = At[2] - Pos[2];
            {
                std::lock_guard Lock(State().FlyMutex);
                State().LastView = {
                    {Pos[0], Pos[1], Pos[2]}, std::atan2(Dx, -Dz), std::atan2(Dy, std::sqrt(Dx * Dx + Dz * Dz)), true};
            }

            Moved = ApplyFlyOrDistanceOverride(Mem, Cam, Eye, Pos, At);
            if (ApplyCameraWiggle(Mem, Cam)) Moved = true;

            std::lock_guard Lock(State().ViewMutex);
            for (int I = 0; I < 3; ++I) {
                State().View.Pos[I] = ReadGuestF32(Mem, Cam + CamPosOffset + 4u * uint32_t(I));
                State().View.At[I] = ReadGuestF32(Mem, Cam + CamAtOffset + 4u * uint32_t(I));
                State().View.Up[I] = ReadGuestF32(Mem, Cam + CamUpOffset + 4u * uint32_t(I));
            }
            const float Scale =
                IsFlyCameraActive() ? GetFlyFov() / 55.0f : State().FovScale.load(std::memory_order_relaxed);
            State().View.FovyDeg = std::min(ReadGuestF32(Mem, Field) * Scale, 120.0f);
            State().View.NearZ = ReadGuestF32(Mem, Field + 4u);
            State().View.FarZ = ReadGuestF32(Mem, Field + 8u);
            State().View.Frame = State().ViewClock.load(std::memory_order_relaxed);
        }
    }

    if (OrigFn) OrigFn(Cpu);
    if (Moved) {
        for (int I = 0; I < 9; ++I) WriteGuestF32(Mem, Cam + 0x34u + 4u * uint32_t(I), Saved[I]);
    }
}

void LookAtCameraHook::Callback(CPUState* Cpu, uint32_t) {
    HandleLookAtCamera(Cpu, LookAtCameraHook::s_orig);
}

void LookAtCamera288Hook::Callback(CPUState* Cpu, uint32_t) {
    HandleLookAtCamera(Cpu, LookAtCamera288Hook::s_orig);
}

void FovHook::Callback(CPUState* Cpu, uint32_t) {
    const uint32_t Field = State().FovField.load(std::memory_order_relaxed);
    const float Scale = IsFlyCameraActive() ? GetFlyFov() / 55.0f : State().FovScale.load(std::memory_order_relaxed);
    if (Field && Scale != 1.0f) {
        const float Deg = static_cast<float>(Cpu->f[1]);
        if (Deg >= 20.0f && Deg <= 120.0f && std::abs(Deg - ReadGuestF32(Cpu->mem, Field)) < 0.01f) {
            Cpu->f[1] = std::min(static_cast<double>(Deg * Scale), 120.0);
            static float Logged = 0.0f;
            if (std::abs(static_cast<float>(Cpu->f[1]) - Logged) > 2.0f) {
                Logged = static_cast<float>(Cpu->f[1]);
                if (GetHost() && GetHost()->log) {
                    GetHost()->log(SPLATMOD_LOG_INFO, "camera", "field of view %.1f -> %.1f", Deg, Logged);
                }
            }
        }
    }
    Orig(Cpu);
}

bool InstallCameraHooks(const SplatModHost* Host) {
    const std::string OffEnv = Utils::GetEnv("SPLATPORT_CAMERA_HOOK");
    if (!OffEnv.empty() && OffEnv[0] == '0') return true;

    bool Ok = true;
    if (Host->game_revision == 288u) {
        const std::string Env288 = Utils::GetEnv("SPLATPORT_CAMERA_HOOK_288");
        if (Env288.empty() || Env288[0] != '0') {
            if (!LookAtCamera288Hook::InstallAt(Host, AddrLookAtCamera288, HookPriority::MEDIUM)) {
                if (Host->log) Host->log(SPLATMOD_LOG_WARN, "camera", "look-at hook (028E6D2C) unavailable");
            }
        }
    }

    if (!LookAtCameraHook::InstallAt(Host, AddrLookAtCamera, HookPriority::MEDIUM)) {
        if (Host->log) Host->log(SPLATMOD_LOG_WARN, "camera", "look-at hook (0281ADB4) unavailable");
        Ok = false;
    }
    if (!FovHook::InstallAt(Host, AddrSetCameraFov, HookPriority::MEDIUM)) {
        if (Host->log) Host->log(SPLATMOD_LOG_WARN, "camera", "field of view hook (0200F24C) unavailable");
        Ok = false;
    }
    return Ok;
}

void UninstallCameraHooks(const SplatModHost* Host) {
    LookAtCamera288Hook::Uninstall(Host);
    LookAtCameraHook::Uninstall(Host);
    FovHook::Uninstall(Host);
}

} // namespace SplatPortEngine::Mods::CinemaCamera
