#include "CameraTransforms.hpp"
#include "CameraState.hpp"
#include "GuestMemory.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <cmath>

namespace SplatPortEngine::Mods::CinemaCamera {

bool ApplyFlyOrDistanceOverride(uint8_t* Mem, uint32_t Cam, uint32_t Eye, const float Pos[3], const float At[3]) {
    if (IsFlyCameraActive()) {
        FlyPose Pose{};
        {
            std::lock_guard Lock(State().FlyMutex);
            FlyPose& Fly = State().FlyState;
            if (!Fly.Started) {
                for (int I = 0; I < 3; ++I) Fly.Pos[I] = Pos[I];
                const float Dx = At[0] - Pos[0];
                const float Dy = At[1] - Pos[1];
                const float Dz = At[2] - Pos[2];
                Fly.Yaw = std::atan2(Dx, -Dz);
                Fly.Pitch = std::atan2(Dy, std::sqrt(Dx * Dx + Dz * Dz));
                Fly.Started = true;
            }
            Pose = Fly;
        }

        const float Fwd[3] = {
            std::sin(Pose.Yaw) * std::cos(Pose.Pitch),
            std::sin(Pose.Pitch),
            -std::cos(Pose.Yaw) * std::cos(Pose.Pitch),
        };
        for (int I = 0; I < 3; ++I) {
            WriteGuestF32(Mem, Cam + 0x34u + 4u * uint32_t(I), Pose.Pos[I]);
            WriteGuestF32(Mem, Cam + 0x40u + 4u * uint32_t(I), Pose.Pos[I] + Fwd[I] * 10.0f);
        }
        WriteGuestF32(Mem, Cam + 0x4Cu, 0.0f);
        WriteGuestF32(Mem, Cam + 0x50u, 1.0f);
        WriteGuestF32(Mem, Cam + 0x54u, 0.0f);
        return true;
    }

    {
        std::lock_guard Lock(State().FlyMutex);
        State().FlyState.Started = false;
    }

    const float DistScale = State().CamDistance.load(std::memory_order_relaxed);
    const float HeightOff = State().CamHeight.load(std::memory_order_relaxed);
    if (DistScale == 1.0f && HeightOff == 0.0f) return false;

    float Focus[3]{};
    float Back[3]{};
    for (int I = 0; I < 3; ++I) {
        Focus[I] = ReadGuestF32(Mem, Eye + 0x0Cu + 4u * uint32_t(I));
        Back[I] = Pos[I] - Focus[I];
    }
    const float Length = Utils::Length3(Back);
    if (!(Length > 5.0f && Length < 400.0f)) return false;

    float MovedPos[3]{};
    float ToOld[3]{};
    float ToNew[3]{};
    float LookDelta[3]{};
    for (int I = 0; I < 3; ++I) {
        MovedPos[I] = Focus[I] + Back[I] * DistScale + (I == 1 ? HeightOff : 0.0f);
        ToOld[I] = Focus[I] - Pos[I];
        ToNew[I] = Focus[I] - MovedPos[I];
        LookDelta[I] = At[I] - Pos[I];
    }
    const float NormOld = Utils::Length3(ToOld);
    const float NormNew = Utils::Length3(ToNew);
    const float Ahead = Utils::Length3(LookDelta);

    float Dir[3]{};
    for (int I = 0; I < 3; ++I) {
        Dir[I] = LookDelta[I] / std::max(Ahead, 1.0e-4f) + ToNew[I] / NormNew - ToOld[I] / NormOld;
    }
    if (!Utils::Normalize3(Dir, 1.0e-3f)) return false;

    const float TargetDist = std::max(Ahead, 1.0f);
    for (int I = 0; I < 3; ++I) {
        WriteGuestF32(Mem, Cam + 0x34u + 4u * uint32_t(I), MovedPos[I]);
        WriteGuestF32(Mem, Cam + 0x40u + 4u * uint32_t(I), MovedPos[I] + Dir[I] * TargetDist);
    }
    return true;
}

bool ApplyCameraWiggle(uint8_t* Mem, uint32_t Cam) {
    const float Wiggle = State().WiggleStrength.load(std::memory_order_relaxed);
    if (Wiggle <= 0.0f) return false;

    float Pos[3]{};
    float At[3]{};
    float Up[3]{};
    for (int I = 0; I < 3; ++I) {
        Pos[I] = ReadGuestF32(Mem, Cam + 0x34u + 4u * uint32_t(I));
        At[I] = ReadGuestF32(Mem, Cam + 0x40u + 4u * uint32_t(I));
        Up[I] = ReadGuestF32(Mem, Cam + 0x4Cu + 4u * uint32_t(I));
    }

    float Dir[3]{At[0] - Pos[0], At[1] - Pos[1], At[2] - Pos[2]};
    const float Len = Utils::Length3(Dir);
    if (!Utils::Normalize3(Dir, 1.0e-4f)) return false;

    const double T = State().WiggleTime.load(std::memory_order_relaxed);
    const float Yaw = Wiggle * static_cast<float>(0.55 * std::sin(T * 0.83) + 0.30 * std::sin(T * 1.91 + 1.3) +
                                                  0.15 * std::sin(T * 3.7 + 0.4));
    const float Pitch =
        Wiggle * 0.75f * static_cast<float>(0.6 * std::sin(T * 0.67 + 0.7) + 0.4 * std::sin(T * 2.3 + 2.1));
    const float Roll = Wiggle * 0.6f * static_cast<float>(std::sin(T * 0.51 + 0.2) * 0.7 + std::sin(T * 1.6) * 0.3);

    const float CosY = std::cos(Yaw);
    const float SinY = std::sin(Yaw);
    float Rot[3]{Dir[0] * CosY - Dir[2] * SinY, Dir[1] + Pitch, Dir[0] * SinY + Dir[2] * CosY};
    if (!Utils::Normalize3(Rot, 0.0f)) return false;

    const std::array<float, 3> Right = Utils::Cross3(Rot, Up);
    for (int I = 0; I < 3; ++I) {
        WriteGuestF32(Mem, Cam + 0x40u + 4u * uint32_t(I), Pos[I] + Rot[I] * Len);
        WriteGuestF32(Mem, Cam + 0x4Cu + 4u * uint32_t(I), Up[I] + Right[I] * Roll);
    }
    return true;
}

} // namespace SplatPortEngine::Mods::CinemaCamera
