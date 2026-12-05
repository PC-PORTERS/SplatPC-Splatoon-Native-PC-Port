#include "Log.hpp"
#include "SkyModel.hpp"
#include "WeatherState.hpp"

#include <algorithm>
#include <cmath>

namespace SplatPortEngine::Mods::Atmosphere {

static int BayerPhase(int Index, int Grid) {
    int X = 0;
    int Y = 0;
    for (int Bit = 0, M = Grid; M > 1; M >>= 1, ++Bit) {
        const int A = (Index >> (2 * Bit)) & 1;
        const int B = (Index >> (2 * Bit + 1)) & 1;
        X = (X << 1) | (A ^ B);
        Y = (Y << 1) | A;
    }
    return Y * Grid + X;
}

void FillWeatherParams(WeatherParams& Params, const WeatherRuntimeState& State, const CameraState& Camera,
                       const SkyState& Sky, const AtmosphereSettings& Settings, uint32_t Width, uint32_t Height,
                       bool IsUnormSrgb) {
    constexpr float DayScale = 7.5f;
    constexpr float AdaptReference = 0.07f;

    for (int I = 0; I < 4; ++I) {
        Params.Cam0[I] = Camera.InverseView[I];
        Params.Cam1[I] = Camera.InverseView[4 + I];
        Params.Cam2[I] = Camera.InverseView[8 + I];
    }
    std::copy(Camera.Projection.begin(), Camera.Projection.end(), Params.Proj);
    Params.DepthRange[0] = Camera.DepthRange[0];
    Params.DepthRange[1] = Camera.DepthRange[1];

    static const bool BloomOff = !GetEnvFlag("SPLATPORT_BLOOM", true);
    Params.DepthRange[2] = BloomOff ? 0.0f : Settings.Bloom / 100.0f * 0.9f;
    Params.DepthRange[3] = Settings.Quality >= 2 ? 0.45f : 0.0f;

    Params.Sun[0] = Sky.Sun[0];
    Params.Sun[1] = Sky.Sun[1];
    Params.Sun[2] = Sky.Sun[2];
    Params.Sun[3] = static_cast<float>(std::fmod(Sky.Seconds, 100000.0));

    Params.Moon[0] = Sky.Moon[0];
    Params.Moon[1] = Sky.Moon[1];
    Params.Moon[2] = Sky.Moon[2];
    Params.Moon[3] = 0.0011f;

    Params.Pole[0] = Sky.Pole[0];
    Params.Pole[1] = Sky.Pole[1];
    Params.Pole[2] = Sky.Pole[2];
    Params.Pole[3] = Sky.StarAngle;

    const int Quality = std::clamp(Settings.Quality, 1, 3);
    Params.Exposure[0] = DayScale;
    Params.Exposure[1] = AdaptReference;
    Params.Exposure[2] = 0.006f * Sky.Lamps;
    Params.Exposure[3] = static_cast<float>(Quality);

    Params.Clouds[0] = Settings.Clouds ? Sky.CloudCover : 0.0f;
    Params.Clouds[1] = Sky.Rain;
    Params.Clouds[2] = static_cast<float>(State.FrameIndex % 100000u);
    const int Grid = Quality >= 3 ? 8 : 4;
    Params.Clouds[3] = static_cast<float>(BayerPhase(static_cast<int>(State.DomeFrames % uint64_t(Grid * Grid)), Grid));

    static CloudClock CloudsClock{};
    const double CloudsTime = CloudsClock.Advance(Sky.Seconds, Settings.CloudSpeed);
    Params.CloudControl[0] = static_cast<float>(std::fmod(CloudsTime, 100000.0));
    Params.CloudControl[1] = Sky.PostOnly ? 1.0f : 0.0f;
    Params.CloudControl[2] = Settings.Clarity / 100.0f;
    Params.CloudControl[3] = IsUnormSrgb ? 1.0f : 0.0f;

    Params.GradeTools[0] = Settings.Gamma / 100.0f;
    Params.GradeTools[1] = Settings.ShadowLift / 100.0f;
    Params.GradeTools[2] = Settings.HighlightSoftness / 100.0f;
    Params.GradeTools[3] = Settings.Sharpness / 100.0f;

    const double WindAngle = Utils::DegToRad(Settings.WindDirection);
    const double Wx = CloudsTime * 0.011;
    const double Wz = CloudsTime * 0.004;
    Params.Wind[0] = static_cast<float>(Wx * std::cos(WindAngle) - Wz * std::sin(WindAngle));
    Params.Wind[1] = static_cast<float>(Wx * std::sin(WindAngle) + Wz * std::cos(WindAngle));
    Params.Wind[2] = Settings.Clouds ? std::clamp(0.7f - Sky.CloudCover * 0.7f, 0.0f, 0.6f) : 0.0f;
    Params.Wind[3] = std::clamp((0.95f - Sky.CloudCover) * 4.0f, 0.0f, 1.0f);

    Params.Target[0] = static_cast<float>(Width);
    Params.Target[1] = static_cast<float>(Height);
    Params.Target[2] = 1.0f / static_cast<float>(Width);
    Params.Target[3] = 1.0f / static_cast<float>(Height);

    if (State.Images.CloudDome.Handle != VK_NULL_HANDLE) {
        Params.Dome[0] = static_cast<float>(State.Images.CloudDome.Width);
        Params.Dome[1] = static_cast<float>(State.Images.CloudDome.Height);
        Params.Dome[2] = 1.0f / Params.Dome[0];
    }
    Params.Dome[3] = static_cast<float>(Grid);

    Params.Effects[0] = Settings.SunRays ? 0.5f : 0.0f;
    Params.Effects[1] = Sky.Wetness;
    Params.Effects[2] = Quality == 1 ? 32.0f : Quality == 2 ? 64.0f : 80.0f;
    Params.Effects[3] = Sky.Lamps;

    if (State.Images.Cover.Handle != VK_NULL_HANDLE) {
        std::copy(State.CoverMapping.begin(), State.CoverMapping.end(), Params.Cover);
    }

    static const float LookStrength = std::clamp(GetEnvFloat("SPLATPORT_LOOK_STRENGTH", 0.3f), 0.0f, 1.0f);
    Params.Look[0] = Settings.RealisticLook ? std::max(LookStrength, 0.001f) : 0.0f;
    static const bool DofOff = !GetEnvFlag("SPLATPORT_DOF", true);
    Params.Look[3] = (DofOff || !Sky.Plaza) ? 0.0f : 2.5f * static_cast<float>(Height) / 1440.0f;

    static const bool HazeOff = !GetEnvFlag("SPLATPORT_HAZE", true);
    static const bool HazeAnywhere = GetEnvFlag("SPLATPORT_HAZE_ANYWHERE", false);
    Params.Taa[2] = (HazeOff || (!Sky.Plaza && !HazeAnywhere)) ? 1.0f : 0.0f;

    Params.Post[0] = Settings.Antialiasing ? 1.0f : 0.0f;
    Params.Post[1] = Settings.FilmLook ? 0.015f : 0.0f;
    Params.Post[2] = Settings.FilmLook ? 2.0f / static_cast<float>(std::max(Width, 1u)) : 0.0f;
    Params.Post[3] = static_cast<float>(State.FrameIndex % 997u);

    static const bool HeroOff = !GetEnvFlag("SPLATPORT_HERO_CLOUD", true);
    const float Coverage =
        CumulusCoverage(Settings.CumulusAmount, Settings.Weather == static_cast<int>(WeatherKind::AfterRain),
                        !HeroOff && Settings.Clouds && Settings.BigCloud);
    const float Clear = Coverage > 0.0f ? 1.0f : 0.0f;
    const float Dx = 0.17f;
    const float Dz = -0.985f;
    const double Cycle = 16.0;
    const double Km = std::fmod(CloudsTime * 0.006 + 6.0, Cycle);
    const float Along = static_cast<float>(Km - Cycle * 0.5);
    const float Life = std::min(std::clamp(static_cast<float>(Km) / 2.5f, 0.0f, 1.0f),
                                std::clamp(static_cast<float>(Cycle - Km) / 2.5f, 0.0f, 1.0f));
    Params.Hero[0] = Clear * Life;
    Params.Hero[1] = Dx * 16.0f + Along * 0.96f;
    Params.Hero[2] = Dz * 16.0f + Along * 0.28f;
    Params.Hero[3] = 0.55f + 0.65f * Coverage;

    const double Km2 = std::fmod(CloudsTime * 0.005 + 3.0, Cycle);
    const float Along2 = static_cast<float>(Km2 - Cycle * 0.5);
    const float Life2 = std::min(std::clamp(static_cast<float>(Km2) / 2.5f, 0.0f, 1.0f),
                                 std::clamp(static_cast<float>(Cycle - Km2) / 2.5f, 0.0f, 1.0f));
    Params.Extra[0] = 1.5f * std::clamp((Sky.CloudCover - 0.25f) / 0.5f, 0.0f, 1.0f) * (1.0f - 0.6f * Sky.Rain);
    Params.Extra[1] = -Dx * 18.0f - Along2 * 0.9f;
    Params.Extra[2] = -Dz * 18.0f + Along2 * 0.35f;
    Params.Extra[3] = Coverage > 0.3f ? Clear * Life2 : 0.0f;

    Params.Cinema[0] = Settings.FocusBlur / 100.0f * 9.0f * static_cast<float>(Height) / 1440.0f;
    Params.Cinema[1] = Settings.Vignette / 100.0f;
    Params.Cinema[2] = Settings.WhiteBalance / 50.0f;

    Params.Picture[0] = Settings.Saturation / 100.0f;
    Params.Picture[1] = Settings.Contrast / 100.0f;
    Params.Picture[2] = Settings.Exposure / 4.0f;
    Params.Picture[3] = Settings.Fog / 100.0f;

    if (!Sky.Plaza) {
        Params.Clouds[1] = 0.0f;
        Params.Effects[1] = 0.0f;
    }

    Params.Storm[0] = Sky.Lightning;
    Params.Storm[1] = Sky.BoltSeed;
    Params.Storm[2] = std::cos(Sky.BoltAzimuth);
    Params.Storm[3] = std::sin(Sky.BoltAzimuth);

    if (Sky.PostOnly) {
        Params.Clouds[0] = 0.0f;
        Params.Clouds[1] = 0.0f;
        Params.Effects[0] = 0.0f;
        Params.Effects[1] = 0.0f;
        Params.Hero[0] = 0.0f;
        Params.Extra[0] = 0.0f;
        Params.Extra[3] = 0.0f;
        Params.Taa[2] = 1.0f;
        Params.Picture[3] = 0.0f;
        Params.Storm[0] = 0.0f;
        Params.Wind[2] = 0.0f;
        Params.Wind[3] = 0.0f;
        Params.Exposure[2] = 0.0f;
    }
}

} // namespace SplatPortEngine::Mods::Atmosphere
