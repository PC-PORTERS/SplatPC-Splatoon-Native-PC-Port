#pragma once

#include <array>
#include <cstdint>

namespace SplatPortEngine::Mods::Atmosphere {

struct SceneGraphicsPolicy {
    bool Environment{false};
    bool PostOnly{false};
};

struct SkyState {
    int SceneType{-1};
    int SceneId{-1};
    bool Active{false};
    bool Plaza{false};
    bool PostOnly{false};
    float Sun[3]{0.0f, 1.0f, 0.0f};
    float Moon[3]{0.0f, -1.0f, 0.0f};
    float Pole[3]{0.0f, 1.0f, 0.0f};
    float SunElevation{50.0f};
    float MoonElevation{-50.0f};
    float StarAngle{0.0f};
    float Hour{14.5f};
    float CloudCover{0.3f};
    float Rain{0.0f};
    float Wetness{0.0f};
    float Lamps{0.0f};
    double Seconds{0.0};
    float Lightning{0.0f};
    float BoltAzimuth{0.0f};
    float BoltSeed{0.0f};
};

class EnvLightEngine {
public:
    static SceneGraphicsPolicy EvaluateSceneGraphics(int Type, bool Anywhere = true, bool Levels = true,
                                                     bool Every = false);
    static bool OnlineKeepsGraphics(int Type);
    static std::array<float, 3> BacklightColor(const std::array<float, 3>& Original, const std::array<float, 3>& Light,
                                               bool Moonlit, float Moon, float Rim);
    static std::array<float, 3> AmbientFromEnvironment(const std::array<float, 3>& Original,
                                                       const std::array<float, 3>& Reference,
                                                       const std::array<float, 3>& Environment);
    static float NightLampIntensity(float Original, bool Enabled, float Night, float Ceiling);

    static void OnFrameSwap(uint8_t* Mem, uint64_t SwapCount);
    static SkyState GetSkyState();
    static void Shutdown();
};

} // namespace SplatPortEngine::Mods::Atmosphere
