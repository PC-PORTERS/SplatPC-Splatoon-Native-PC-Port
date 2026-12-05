#pragma once

#include <array>
#include <cstdint>

namespace SplatPortEngine::Mods::CinemaCamera {

enum class CameraRequestKind {
    FlyCamera,
    FlyZoom,
    SaveFlySpot,
    GoFlySpot,
    SaveSpawn,
    SpawnAt,
    SpawnAtCamera,
    Photo,
    CinemaMode,
};

// Plaza uses two LookAtCamera instances; identify them by matching the player eye once.
struct MainCameraIdentity {
    uint32_t Field{0};
    std::array<uint32_t, 2> Cameras{};

    bool Matches(uint32_t CurrentField, uint32_t Camera, bool AtPlayerEye) {
        if (CurrentField != Field) {
            Field = CurrentField;
            Cameras = {};
        }

        if (!Field || !Camera) return false;

        for (uint32_t Id : Cameras) {
            if (Id == Camera) return true;
        }

        if (!AtPlayerEye) return false;

        for (uint32_t& Id : Cameras) {
            if (!Id) {
                Id = Camera;
                return true;
            }
        }

        return false;
    }
};

struct FlyPose {
    float Pos[3]{0.0f, 0.0f, 0.0f};
    float Yaw{0.0f};
    float Pitch{0.0f};
    bool Started{false};
};

struct FlyInputState {
    float Yaw{0.0f};
    float Pitch{0.0f};
    float Move{0.0f};
    float Side{0.0f};
    float Up{0.0f};
    bool Fast{false};
};

} // namespace SplatPortEngine::Mods::CinemaCamera
