#pragma once

#include "EnvLightTypes.hpp"

#include <future>
#include <utility>
#include <vector>

namespace SplatPortEngine::Mods::Atmosphere {

struct EnvLampEntry {
    EnvParam Intensity{};
    EnvParam Enable{};
    float Intensity0{0.0f};
    bool Enable0{false};
};

struct EnvBloomEntry {
    EnvParam Enable{};
    EnvParam Intensity{};
    bool Enable0{false};
    float Intensity0{0.0f};
};

struct EnvDriverState {
    std::future<FoundEnvData> Job;
    FoundEnvData Found{};
    bool Ready{false};
    std::vector<EnvLightEntry> Lights;
    EnvLightEntry* Main{nullptr};
    float Fade{0.0f};
    std::vector<EnvHemiEntry> Hemis;
    std::vector<EnvFogEntry> Fogs;
    std::vector<EnvLampEntry> Lamps;
    std::vector<EnvParam> Bakes;
    std::vector<float> Bake0;
    EnvBloomEntry Bloom{};
    bool HasBloom{false};
    std::vector<std::pair<EnvParam, bool>> Flares;
    bool Applied{false};
    Vec3 AppliedLight{0.0f, 0.0f, 0.0f};
    uint64_t PlazaFrames{0};
    uint64_t RetryAt{0};
    std::vector<const EnvParam*> Written;

    bool IsValidParam(const uint8_t* Mem, const EnvParam& Param) const;
    bool AllValid(const uint8_t* Mem) const;
    Vec3 GetVec3(const uint8_t* Mem, const EnvParam& Param) const;
    void PutVec3(uint8_t* Mem, const EnvParam& Param, const Vec3& Vec);
    void Reset();
    void Adopt(const uint8_t* Mem);
    void Restore(uint8_t* Mem);
};

void DriveEnvLights(uint8_t* Mem, EnvDriverState& Driver, const CelestialState& Sky, float Overcast, float Rain,
                    float Flash, float& LampsOut, bool Plaza);

} // namespace SplatPortEngine::Mods::Atmosphere
