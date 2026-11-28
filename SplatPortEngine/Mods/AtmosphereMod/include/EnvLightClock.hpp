#pragma once

#include "Settings.hpp"
#include "SkyModel.hpp"

#include <chrono>
#include <cstdint>

namespace SplatPortEngine::Mods::Atmosphere {

struct WeatherClockState {
    std::chrono::steady_clock::time_point Last{};
    double Hour{14.5};
    double Seconds{0.0};
    int TimeSetting{-1};
    bool CycleSetting{false};
    float Cloud{0.3f};
    float Rain{0.0f};
    float Wet{0.0f};
    float Overcast{0.0f};
    bool First{true};
    int WeatherSetting{-1};
    int Live{0};
    double LiveUntil{0.0};
    double StrikeAt{-100.0};
    double NextStrike{0.0};
    float BoltAzimuth{0.0f};
    float BoltSeed{0.0f};
    float Flash{0.0f};
    uint32_t Rng{0x9E3779B9u};

    float NextRandom();
};

void AdvanceWeatherClock(WeatherClockState& Clock, const AtmosphereSettings& Settings);

struct EnvElevationKey {
    float Elevation{0.0f};
    Vec3 Sky{};
    Vec3 Ground{};
    float Intensity{0.0f};
    Vec3 Fog{};
    float FogAlpha{0.0f};
    float FogStart{0.0f};
    float FogEnd{0.0f};
};

EnvElevationKey KeyAtElevation(float Elevation);
EnvElevationKey& DayReferenceKey();

} // namespace SplatPortEngine::Mods::Atmosphere
