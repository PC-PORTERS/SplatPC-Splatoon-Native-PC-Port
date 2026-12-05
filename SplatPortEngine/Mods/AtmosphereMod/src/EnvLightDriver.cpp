#include "EnvLight.hpp"
#include "EnvLightClock.hpp"
#include "EnvLightDriverState.hpp"
#include "Log.hpp"
#include "Settings.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>

namespace SplatPortEngine::Mods::Atmosphere {

static EnvDriverState DriverState{};
static WeatherClockState WeatherClock{};
static std::mutex SkyStateMutex;
static SkyState SharedSkyState{};

static float Luma(const Vec3& C) {
    return 0.2126f * C[0] + 0.7152f * C[1] + 0.0722f * C[2];
}

SceneGraphicsPolicy EnvLightEngine::EvaluateSceneGraphics(int Type, bool Anywhere, bool Levels, bool Every) {
    if (Type == 1) return {false, Levels};
    if (Type <= 0 || Type == 16) return {};
    return {Type == 2 || (Anywhere && (Every || Type == 3 || Type == 5 || Type == 6)), false};
}

bool EnvLightEngine::OnlineKeepsGraphics(int Type) {
    return Type == 2 || Type == 3 || Type == 5 || Type == 6;
}

std::array<float, 3> EnvLightEngine::BacklightColor(const std::array<float, 3>& Original,
                                                    const std::array<float, 3>& Light, bool Moonlit, float Moon,
                                                    float Rim) {
    std::array<float, 3> Out{};
    Rim = std::clamp(Rim, 0.0f, 1.0f);
    for (unsigned I = 0; I < 3; ++I) {
        Out[I] = Moonlit ? Light[I] * 0.025f * std::clamp(Moon, 0.0f, 1.0f)
                         : Light[I] * (Original[I] * (1.0f - Rim) + 0.12f * Rim);
    }
    return Out;
}

std::array<float, 3> EnvLightEngine::AmbientFromEnvironment(const std::array<float, 3>& Original,
                                                            const std::array<float, 3>& Reference,
                                                            const std::array<float, 3>& Environment) {
    const float Scale = Luma(Original) / std::max(Luma(Reference), 0.001f);
    return {Environment[0] * Scale, Environment[1] * Scale, Environment[2] * Scale};
}

float EnvLightEngine::NightLampIntensity(float Original, bool Enabled, float Night, float Ceiling) {
    const float N = std::clamp(Night, 0.0f, 1.0f);
    return (Enabled ? Original : std::min(Original, Ceiling) * N) * (1.0f + 0.6f * N);
}

void EnvLightEngine::OnFrameSwap(uint8_t* Mem, uint64_t SwapCount) {
    if (!Mem) return;
    RunEnvDiagnostics(Mem, SwapCount);

    static const bool Enabled = GetEnvFlag("SPLATPORT_ENV_LIGHT", true);
    static const bool Anywhere = GetEnvFlag("SPLATPORT_SHADERS_ANYWHERE", true);
    static const bool Every = GetEnvString("SPLATPORT_SHADERS_ANYWHERE") == "all";
    static const bool LevelEffects = GetEnvFlag("SPLATPORT_LEVEL_EFFECTS", true);

    const SplatModHost* Host = GetHostHandle();
    int SceneId = -1;
    const int SceneType = (Host && Host->active_scene_type) ? Host->active_scene_type(Mem, &SceneId) : 0;
    const bool Online = Host && Host->is_online_mode && Host->is_online_mode();
    const bool Plaza = (SceneType == 2);

    const SceneGraphicsPolicy Policy = (Online && !OnlineKeepsGraphics(SceneType))
                                           ? SceneGraphicsPolicy{}
                                           : EvaluateSceneGraphics(SceneType, Anywhere, LevelEffects, Every);
    const bool World = Policy.Environment;
    const bool PostOnly = Policy.PostOnly;

    const AtmosphereSettings Settings = SettingsStore::Get();
    const bool On = (Settings.Quality != static_cast<int>(ShaderQuality::Off)) && (World || PostOnly);

    AdvanceWeatherClock(WeatherClock, Settings);
    const CelestialState Sky = ComputeCelestial(WeatherClock.Hour);
    float Lamps = std::max(Smoothstep(4.0f, -5.0f, Sky.SunElevation), 0.45f * WeatherClock.Overcast);

    static int LightScene = -2;
    static int LightType = -2;
    if (!(World || PostOnly) || SceneId != LightScene || SceneType != LightType) {
        if (DriverState.Ready && DriverState.AllValid(Mem)) DriverState.Restore(Mem);
        if (DriverState.Ready || DriverState.Job.valid()) DriverState.Reset();
        DriverState.PlazaFrames = 0;
        LightScene = SceneId;
        LightType = SceneType;
    }

    if (World || PostOnly) {
        ++DriverState.PlazaFrames;
        if (DriverState.Ready && !DriverState.AllValid(Mem)) {
            LogInfo("env", "plaza lights moved; searching again");
            DriverState.Reset();
            DriverState.RetryAt = DriverState.PlazaFrames + 60u;
        }
        if (Plaza && Enabled && On && !DriverState.Ready && !DriverState.Job.valid() && DriverState.PlazaFrames > 20u &&
            DriverState.PlazaFrames >= DriverState.RetryAt) {
            DriverState.Job =
                std::async(std::launch::async, SearchEnvObjects, static_cast<const uint8_t*>(Mem), "PlazaDay");
        }
        if (DriverState.Job.valid() && DriverState.Job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            DriverState.Found = DriverState.Job.get();
            DriverState.Job = {};
            DriverState.Adopt(Mem);
            DriverState.Ready = !DriverState.Lights.empty() && DriverState.AllValid(Mem);
            if (!DriverState.Ready) {
                DriverState.Reset();
                DriverState.RetryAt = DriverState.PlazaFrames + 60u;
            }
        }
        if (DriverState.Ready) {
            if (On && Enabled && Plaza) {
                DriveEnvLights(Mem, DriverState, Sky, WeatherClock.Overcast, WeatherClock.Rain, WeatherClock.Flash,
                               Lamps, Plaza);
            } else {
                DriverState.Restore(Mem);
            }
        }
    }

    std::lock_guard Lock(SkyStateMutex);
    SharedSkyState.Active = On;
    SharedSkyState.SceneType = SceneType;
    SharedSkyState.SceneId = SceneId;
    SharedSkyState.Plaza = Plaza;
    SharedSkyState.PostOnly = PostOnly;
    std::memcpy(SharedSkyState.Sun, Sky.Sun.data(), sizeof(SharedSkyState.Sun));
    std::memcpy(SharedSkyState.Moon, Sky.Moon.data(), sizeof(SharedSkyState.Moon));
    std::memcpy(SharedSkyState.Pole, Sky.Pole.data(), sizeof(SharedSkyState.Pole));
    SharedSkyState.SunElevation = Sky.SunElevation;
    SharedSkyState.MoonElevation = Sky.MoonElevation;
    SharedSkyState.StarAngle = Sky.StarAngle;
    SharedSkyState.Hour = static_cast<float>(WeatherClock.Hour);
    SharedSkyState.CloudCover = WeatherClock.Cloud;
    SharedSkyState.Rain = WeatherClock.Rain;
    SharedSkyState.Wetness = WeatherClock.Wet;
    SharedSkyState.Lamps = Lamps;
    SharedSkyState.Seconds = WeatherClock.Seconds;
    SharedSkyState.Lightning = WeatherClock.Flash;
    SharedSkyState.BoltAzimuth = WeatherClock.BoltAzimuth;
    SharedSkyState.BoltSeed = WeatherClock.BoltSeed;

    if (On && !Plaza) {
        const float Len = Utils::Length3(GameSunDirection.data());
        for (int I = 0; I < 3; ++I) SharedSkyState.Sun[I] = GameSunDirection[I] / Len;
        if (PostOnly && DriverState.Ready && DriverState.Main) {
            const Vec3 M = DriverState.Main->Dir0;
            const float Mlen = Utils::Length3(M.data());
            const float Sign = M[1] < 0.0f ? -1.0f : 1.0f;
            if (Mlen > 1e-4f) {
                for (int I = 0; I < 3; ++I) SharedSkyState.Sun[I] = Sign * M[I] / Mlen;
            }
        }
        SharedSkyState.SunElevation = Utils::RadToDeg(std::asin(std::clamp(SharedSkyState.Sun[1], -1.0f, 1.0f)));
        SharedSkyState.Moon[0] = -SharedSkyState.Sun[0];
        SharedSkyState.Moon[1] = -std::abs(SharedSkyState.Sun[1]);
        SharedSkyState.Moon[2] = -SharedSkyState.Sun[2];
        SharedSkyState.MoonElevation = -SharedSkyState.SunElevation;
        SharedSkyState.Hour = 14.5f;
        SharedSkyState.Lamps = 0.0f;
        SharedSkyState.CloudCover = std::min(WeatherClock.Cloud, 0.5f);
        SharedSkyState.Rain = 0.0f;
        SharedSkyState.Wetness = 0.0f;
        SharedSkyState.Lightning = 0.0f;
    }
}

SkyState EnvLightEngine::GetSkyState() {
    std::lock_guard Lock(SkyStateMutex);
    return SharedSkyState;
}

void EnvLightEngine::Shutdown() {
    DriverState.Reset();
    std::lock_guard Lock(SkyStateMutex);
    SharedSkyState = {};
}

} // namespace SplatPortEngine::Mods::Atmosphere
