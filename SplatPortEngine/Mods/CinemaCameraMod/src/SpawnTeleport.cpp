#include "CameraSearch.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Mods::CinemaCamera {

static std::mutex SpawnMutex;
static SpawnTracker GSpawnTracker;

static std::vector<uint32_t> CollectPlayerCopies(const SplatModHost* Host, const uint8_t* Mem, uint32_t Base,
                                                 const float* Pos) {
    std::vector<uint32_t> Out;
    if (!Base || Base < 0x400u) return Out;
    if (Host && Host->memory_accessible && !Host->memory_accessible(Mem, Base - 0x400u, 0xA00u)) return Out;

    for (uint32_t Addr = Base - 0x400u; Addr < Base + 0x600u; Addr += 4u) {
        if (std::abs(ReadGuestF32(Mem, Addr) - Pos[0]) < 0.01f &&
            std::abs(ReadGuestF32(Mem, Addr + 4u) - Pos[1]) < 0.01f &&
            std::abs(ReadGuestF32(Mem, Addr + 8u) - Pos[2]) < 0.01f) {
            Out.push_back(Addr);
        }
    }

    return Out;
}

void RunSpawnDiagnosticTest(const SplatModHost* Host, uint64_t SwapCount) {
    static const uint64_t SpawnTestFrame = [] {
        const std::string Env = Utils::GetEnv("SPLATPORT_SPAWN_TEST");
        return Env.empty() ? 0ull : std::strtoull(Env.c_str(), nullptr, 10);
    }();
    if (!SpawnTestFrame) return;

    State().SpawnWanted.store(true, std::memory_order_relaxed);
    if (SwapCount == SpawnTestFrame) {
        const bool Saved = SaveSpawnSpot(0);
        if (Host && Host->log) {
            std::lock_guard Lock(SpawnMutex);
            Host->log(SPLATMOD_LOG_DEBUG, "spawn-test", "save %d at %.1f %.1f %.1f", int(Saved), GSpawnTracker.Now[0],
                      GSpawnTracker.Now[1], GSpawnTracker.Now[2]);
        }
    }
    if (SwapCount == SpawnTestFrame + 300u) {
        const bool Spawned = SpawnAtSpot(0);
        if (Host && Host->log) {
            std::lock_guard Lock(SpawnMutex);
            Host->log(SPLATMOD_LOG_DEBUG, "spawn-test", "spawn %d from %.1f %.1f %.1f", int(Spawned),
                      GSpawnTracker.Now[0], GSpawnTracker.Now[1], GSpawnTracker.Now[2]);
        }
    }
    if (SwapCount > SpawnTestFrame + 300u && (SwapCount - SpawnTestFrame - 300u) % 30u == 0u &&
        SwapCount < SpawnTestFrame + 480u && Host && Host->log) {
        std::lock_guard Lock(SpawnMutex);
        Host->log(SPLATMOD_LOG_DEBUG, "spawn-test", "+%llu: %.1f %.1f %.1f",
                  static_cast<unsigned long long>(SwapCount - SpawnTestFrame - 300u), GSpawnTracker.Now[0],
                  GSpawnTracker.Now[1], GSpawnTracker.Now[2]);
    }
}

void StepSpawnTeleport(const SplatModHost* Host, uint8_t* Mem, const FovTracker& Tracker) {
    std::lock_guard Lock(SpawnMutex);
    SpawnTracker& Sp = GSpawnTracker;
    Sp.NowValid = false;

    if (Tracker.Ready) {
        const uint32_t Eye = Tracker.Found.Field - 0xCCu;
        for (int I = 0; I < 3; ++I) Sp.Now[I] = ReadGuestF32(Mem, Eye - 0x1Cu + 4u * uint32_t(I));

        const float Fx = ReadGuestF32(Mem, Eye + 0x0Cu) - Sp.Now[0];
        const float Fz = ReadGuestF32(Mem, Eye + 0x14u) - Sp.Now[2];
        Sp.NowValid = std::isfinite(Sp.Now[0]) && std::isfinite(Sp.Now[1]) && std::isfinite(Sp.Now[2]) &&
                      (Fx * Fx + Fz * Fz) < (60.0f * 60.0f);

        if (Sp.Pending && Sp.NowValid) {
            const auto Copies = CollectPlayerCopies(Host, Mem, Sp.Base, Sp.Now);
            if (Copies.size() >= 3) {
                for (uint32_t Addr : Copies) {
                    for (int I = 0; I < 3; ++I) WriteGuestF32(Mem, Addr + 4u * uint32_t(I), Sp.Target[I]);
                }
                if (Host && Host->log) {
                    Host->log(SPLATMOD_LOG_INFO, "spawn", "character to %.1f %.1f %.1f (%zu copies)", Sp.Target[0],
                              Sp.Target[1], Sp.Target[2], Copies.size());
                }
                Sp.Pending = false;
            } else if (!Sp.Job.valid()) {
                Sp.Base = 0;
                const std::array<float, 3> Pos{Sp.Now[0], Sp.Now[1], Sp.Now[2]};
                Sp.Job =
                    std::async(std::launch::async, FindPlayerCopy, Host, static_cast<const uint8_t*>(Mem), Pos, Eye);
            }
        }
    } else {
        Sp.Pending = false;
    }

    if (Sp.Job.valid() && Sp.Job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        Sp.Base = Sp.Job.get();
        Sp.Job = {};
        if (Host && Host->log) {
            Host->log(SPLATMOD_LOG_INFO, "spawn", "player object %s %08X", Sp.Base ? "at" : "not found", Sp.Base);
        }
        if (!Sp.Base) Sp.Pending = false;
    }
}

bool IsSpawnSpotSaved(int Slot) {
    if (Slot < 0 || Slot > 2) return false;
    std::lock_guard Lock(SpawnMutex);
    return GSpawnTracker.Saved[Slot];
}

bool SaveSpawnSpot(int Slot) {
    State().SpawnWanted.store(true, std::memory_order_relaxed);
    std::lock_guard Lock(SpawnMutex);
    if (Slot < 0 || Slot > 2 || !GSpawnTracker.NowValid) return false;
    std::copy(GSpawnTracker.Now, GSpawnTracker.Now + 3, GSpawnTracker.Spots[Slot]);
    GSpawnTracker.Saved[Slot] = true;
    return true;
}

bool SpawnAtSpot(int Slot) {
    std::lock_guard Lock(SpawnMutex);
    if (Slot < 0 || Slot > 2 || !GSpawnTracker.Saved[Slot] || !GSpawnTracker.NowValid) return false;
    std::copy(GSpawnTracker.Spots[Slot], GSpawnTracker.Spots[Slot] + 3, GSpawnTracker.Target);
    GSpawnTracker.Pending = true;
    return true;
}

bool SpawnAtCamera() {
    FlyPose Pose{};
    {
        std::lock_guard Lock(State().FlyMutex);
        Pose = (IsFlyCameraActive() && State().FlyState.Started) ? State().FlyState : State().LastView;
    }
    if (!Pose.Started) return false;

    std::lock_guard Lock(SpawnMutex);
    if (!GSpawnTracker.NowValid) return false;
    GSpawnTracker.Target[0] = Pose.Pos[0] + std::sin(Pose.Yaw) * 20.0f;
    GSpawnTracker.Target[1] = Pose.Pos[1];
    GSpawnTracker.Target[2] = Pose.Pos[2] - std::cos(Pose.Yaw) * 20.0f;
    GSpawnTracker.Pending = true;
    return true;
}

} // namespace SplatPortEngine::Mods::CinemaCamera
