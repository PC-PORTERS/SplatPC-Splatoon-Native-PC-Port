#pragma once

#include "CameraState.hpp"
#include "GuestMemory.hpp"

#include <array>
#include <cstdint>
#include <future>

namespace SplatPortEngine::Mods::CinemaCamera {

struct FovSearchResult {
    uint32_t Field{0};
    float Original{0.0f};
};

struct FovTracker {
    std::future<FovSearchResult> Job;
    FovSearchResult Found;
    bool Ready{false};
    uint64_t RetryAt{0};

    void Reset() {
        Job = {};
        Found = {};
        Ready = false;
    }

    bool IsValid(const uint8_t* Mem) const {
        if (!Found.Field) return false;
        const float Deg = ReadGuestF32(Mem, Found.Field);
        const float NearZ = ReadGuestF32(Mem, Found.Field + 4u);
        const float FarZ = ReadGuestF32(Mem, Found.Field + 8u);
        return Deg >= 30.0f && Deg <= 100.0f && NearZ > 0.05f && FarZ > NearZ * 100.0f;
    }
};

struct SpawnTracker {
    std::future<uint32_t> Job;
    uint32_t Base{0};
    float Now[3]{0.0f, 0.0f, 0.0f};
    bool NowValid{false};
    float Spots[3][3]{};
    bool Saved[3]{};
    bool Pending{false};
    float Target[3]{0.0f, 0.0f, 0.0f};
};

FovSearchResult FindFovField(const SplatModHost* Host, const uint8_t* Mem);
uint32_t FindPlayerCopy(const SplatModHost* Host, const uint8_t* Mem, std::array<float, 3> Pos, uint32_t CameraEye);
void UpdateFovAndSpawn(const SplatModHost* Host, uint8_t* Mem, uint64_t SwapCount, uint64_t WorldFrames,
                       bool CameraScene, const CameraSettings& Settings);
void StepSpawnTeleport(const SplatModHost* Host, uint8_t* Mem, const FovTracker& Tracker);
void RunSpawnDiagnosticTest(const SplatModHost* Host, uint64_t SwapCount);
void ResetSearchTrackers();

} // namespace SplatPortEngine::Mods::CinemaCamera
