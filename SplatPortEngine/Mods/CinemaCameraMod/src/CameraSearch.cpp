#include "CameraSearch.hpp"
#include "Utils/Math.hpp"

#include <chrono>
#include <cmath>
#include <vector>

namespace SplatPortEngine::Mods::CinemaCamera {

static FovTracker GFovTracker;

FovSearchResult FindFovField(const SplatModHost* Host, const uint8_t* Mem) {
    struct ProjectionSample {
        float NearZ;
        float FarZ;
        float Fovy;
    };

    std::vector<ProjectionSample> Projections;
    ForEachHeapRegion(Host, Mem, [&](uint32_t Lo, uint32_t Hi) {
        for (uint32_t Addr = Lo; Addr + 28u <= Hi; Addr += 4u) {
            if (splatmod_read32(Mem, Addr) == 0u) continue;
            const float NearZ = ReadGuestF32(Mem, Addr);
            const float FarZ = ReadGuestF32(Mem, Addr + 4u);
            const float Fovy = ReadGuestF32(Mem, Addr + 8u);
            if (!(NearZ > 0.05f && NearZ < 100.0f && FarZ > NearZ * 100.0f && FarZ < 1.0e6f && Fovy > 0.4f &&
                  Fovy < 2.0f)) {
                continue;
            }
            const float SinHalf = ReadGuestF32(Mem, Addr + 12u);
            if (std::abs(SinHalf - std::sin(Fovy * 0.5f)) > 1.0e-3f && std::abs(SinHalf - std::sin(Fovy)) > 1.0e-3f) {
                continue;
            }
            Projections.push_back({NearZ, FarZ, Fovy});
        }
    });

    FovSearchResult Best{};
    if (Projections.empty()) return Best;

    ForEachHeapRegion(Host, Mem, [&](uint32_t Lo, uint32_t Hi) {
        for (uint32_t Addr = Lo; Addr + 12u <= Hi && !Best.Field; Addr += 4u) {
            if (splatmod_read32(Mem, Addr) == 0u) continue;
            const float Deg = ReadGuestF32(Mem, Addr);
            if (!(Deg >= 30.0f && Deg <= 100.0f)) continue;
            const float NearZ = ReadGuestF32(Mem, Addr + 4u);
            const float FarZ = ReadGuestF32(Mem, Addr + 8u);
            for (const auto& Proj : Projections) {
                if (NearZ == Proj.NearZ && FarZ == Proj.FarZ && std::abs(Utils::DegToRad(Deg) - Proj.Fovy) < 1.0e-3f) {
                    Best = {Addr, Deg};
                    break;
                }
            }
        }
    });

    return Best;
}

uint32_t FindPlayerCopy(const SplatModHost* Host, const uint8_t* Mem, std::array<float, 3> Pos, uint32_t CameraEye) {
    std::vector<uint32_t> Hits;
    ForEachHeapRegion(Host, Mem, [&](uint32_t Lo, uint32_t Hi) {
        for (uint32_t Addr = Lo; Addr + 12u <= Hi; Addr += 4u) {
            if (ReadGuestF32(Mem, Addr) == Pos[0] && ReadGuestF32(Mem, Addr + 4u) == Pos[1] &&
                ReadGuestF32(Mem, Addr + 8u) == Pos[2] && (Addr + 0x200u < CameraEye || Addr > CameraEye + 0x300u)) {
                Hits.push_back(Addr);
            }
        }
    });

    uint32_t Best = 0;
    size_t Most = 0;
    for (size_t I = 0; I < Hits.size(); ++I) {
        size_t Nearby = 0;
        for (uint32_t Hit : Hits) {
            if (Hit + 0x400u >= Hits[I] && Hit < Hits[I] + 0x600u) ++Nearby;
        }
        if (Nearby > Most) {
            Most = Nearby;
            Best = Hits[I];
        }
    }

    return Most >= 4 ? Best : 0u;
}

void UpdateFovAndSpawn(const SplatModHost* Host, uint8_t* Mem, uint64_t SwapCount, uint64_t WorldFrames,
                       bool CameraScene, const CameraSettings& Settings) {
    FovTracker& Tracker = GFovTracker;
    const bool WantFov = CameraScene && Settings.CameraFov != 55;

    if (!CameraScene || WorldFrames < 2u) {
        Tracker.Reset();
        Tracker.RetryAt = 0;
        std::lock_guard Lock(State().ViewMutex);
        State().MainCameras = {};
    } else {
        if (Tracker.Ready && !Tracker.IsValid(Mem)) Tracker.Reset();

        const bool NeedSearch = WantFov || Settings.CameraDistance != 100 || Settings.CameraHeight != 0 ||
                                IsFlyCameraActive() || State().SpawnWanted.load(std::memory_order_relaxed) ||
                                Settings.CameraMotion;
        if (NeedSearch && !Tracker.Ready && !Tracker.Job.valid() && WorldFrames > 15u &&
            WorldFrames >= Tracker.RetryAt) {
            Tracker.Job = std::async(std::launch::async, FindFovField, Host, static_cast<const uint8_t*>(Mem));
        }

        if (Tracker.Job.valid() && Tracker.Job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            Tracker.Found = Tracker.Job.get();
            Tracker.Job = {};
            Tracker.Ready = Tracker.Found.Field != 0;
            if (!Tracker.Ready) Tracker.RetryAt = WorldFrames + 90u;
            if (Host && Host->log) {
                Host->log(SPLATMOD_LOG_INFO, "camera", "field of view %s at %08X (%.1f degrees)",
                          Tracker.Ready ? "found" : "not found", Tracker.Found.Field, Tracker.Found.Original);
            }
        }
    }

    State().FovField.store(Tracker.Ready ? Tracker.Found.Field : 0u, std::memory_order_relaxed);
    RunSpawnDiagnosticTest(Host, SwapCount);
    StepSpawnTeleport(Host, Mem, Tracker);
    State().FovScale.store(WantFov ? static_cast<float>(Settings.CameraFov) / 55.0f : 1.0f, std::memory_order_relaxed);
}

void ResetSearchTrackers() {
    GFovTracker.Reset();
    GFovTracker.RetryAt = 0;
}

} // namespace SplatPortEngine::Mods::CinemaCamera
