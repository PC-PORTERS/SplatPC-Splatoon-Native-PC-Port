#pragma once

#include "Utils/Math.hpp"

#include <array>

namespace SplatPortEngine::Mods::Atmosphere {

using Utils::Pi;
using Vec3 = std::array<float, 3>;

inline constexpr double TokyoLatitude = Utils::DegToRad(35.7);
inline constexpr double MidMayDeclination = Utils::DegToRad(15.0);
inline constexpr Vec3 GameSunDirection = {0.3687f, 0.766f, 0.5265f};

struct SkyFrame {
    double ReferenceHour{14.5};
    double CosAngle{1.0};
    double SinAngle{0.0};
};

struct CelestialState {
    Vec3 Sun{0.0f, 1.0f, 0.0f};
    Vec3 Moon{0.0f, -1.0f, 0.0f};
    Vec3 Pole{0.0f, 1.0f, 0.0f};
    float SunElevation{50.0f};
    float MoonElevation{-50.0f};
    float StarAngle{0.0f};
};

std::array<double, 3> LocalSolarDirection(double Hour, double Declination);
const SkyFrame& GetSkyFrame();
Vec3 LocalToWorldSky(const std::array<double, 3>& Vec);
CelestialState ComputeCelestial(double Hour);
using Utils::Smoothstep;
double AirMass(double ElevationDeg);
Vec3 SunTransmittance(double ElevationDeg);

} // namespace SplatPortEngine::Mods::Atmosphere
