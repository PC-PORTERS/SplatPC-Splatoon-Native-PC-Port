#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace SplatPortEngine::Mods::Atmosphere {

struct CameraState {
    std::array<float, 12> InverseView{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    std::array<float, 4> Projection{1.0f, 1.777778f, 1.0f, 10000.0f};
    std::array<float, 2> DepthRange{0.0f, 0.0f};
};

struct CloudClock {
    double Seconds{0.0};
    double Last{-1.0};

    double Advance(double Now, int SpeedPercent);
};

// std140 layout shared across all atmosphere and post-process shaders.
struct alignas(16) WeatherParams {
    float Cam0[4]{};
    float Cam1[4]{};
    float Cam2[4]{};
    float Proj[4]{};
    float DepthRange[4]{};
    float Sun[4]{};
    float Moon[4]{};
    float Pole[4]{};
    float Exposure[4]{};
    float Clouds[4]{};
    float Wind[4]{};
    float Target[4]{};
    float Dome[4]{};
    float Effects[4]{};
    float Cover[4]{};
    float Storm[4]{};
    float Post[4]{};
    float Sway[4]{};
    float Look[4]{};
    float Prev0[4]{};
    float Prev1[4]{};
    float Prev2[4]{};
    float Taa[4]{};
    float Hero[4]{};
    float Picture[4]{};
    float Extra[4]{};
    float PrevProj[4]{};
    float Cinema[4]{};
    float CloudControl[4]{};
    float GradeTools[4]{};
};
static_assert(sizeof(WeatherParams) == 30 * 16);

bool SceneColorExtent(uint32_t Width, uint32_t Height, bool Plaza);
bool MatchingSceneAspect(uint32_t Width, uint32_t Height, uint32_t DepthWidth, uint32_t DepthHeight);
uint64_t MeshHash(const void* Bytes, size_t Size);
bool IsSkyMesh(uint64_t Hash, uint32_t Bytes, uint32_t Stride, uint32_t Count);
float CumulusCoverage(int Percent, bool AfterRain, bool Enabled);
bool LookAtCamera(const float* Pos, const float* At, const float* Up, float FovyDeg, float NearZ, float FarZ,
                  float Aspect, CameraState& Out);
bool DecodeCamera(const void* Bytes, size_t Size, CameraState& Out);
double DayHour(int Minutes, bool Cycle, int DurationMinutes, double Seconds);
std::array<float, 3> SunDirectionAtHour(double Hour);

} // namespace SplatPortEngine::Mods::Atmosphere
