#include "SkyModel.hpp"
#include "Log.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace SplatPortEngine::Mods::Atmosphere {

std::array<double, 3> LocalSolarDirection(double Hour, double Declination) {
    const double HourAngle = (Hour - 12.0) * Pi / 12.0;
    const double East = -std::cos(Declination) * std::sin(HourAngle);
    const double North = std::cos(TokyoLatitude) * std::sin(Declination) -
                         std::sin(TokyoLatitude) * std::cos(Declination) * std::cos(HourAngle);
    const double Up = std::sin(TokyoLatitude) * std::sin(Declination) +
                      std::cos(TokyoLatitude) * std::cos(Declination) * std::cos(HourAngle);
    return {East, Up, -North};
}

const SkyFrame& GetSkyFrame() {
    static const SkyFrame Frame = [] {
        const double TargetSin = std::asin(static_cast<double>(GameSunDirection[1]));
        double Low = 12.0;
        double High = 18.5;
        for (int Step = 0; Step < 60; ++Step) {
            const double Mid = (Low + High) * 0.5;
            if (std::asin(LocalSolarDirection(Mid, MidMayDeclination)[1]) > TargetSin)
                Low = Mid;
            else
                High = Mid;
        }

        const std::string Mode = GetEnvString("SPLATPORT_SUN_FRAME");
        double Angle = 0.0;
        if (Mode == "game") {
            const auto Vec = LocalSolarDirection(Low, MidMayDeclination);
            Angle = std::atan2(static_cast<double>(GameSunDirection[2]), static_cast<double>(GameSunDirection[0])) -
                    std::atan2(Vec[2], Vec[0]);
        } else {
            const auto Vec = LocalSolarDirection(18.6, MidMayDeclination);
            Angle = std::atan2(-0.995, 0.10) - std::atan2(Vec[2], Vec[0]);
        }
        return SkyFrame{Low, std::cos(Angle), std::sin(Angle)};
    }();
    return Frame;
}

Vec3 LocalToWorldSky(const std::array<double, 3>& Vec) {
    const SkyFrame& Frame = GetSkyFrame();
    return {static_cast<float>(Vec[0] * Frame.CosAngle - Vec[2] * Frame.SinAngle), static_cast<float>(Vec[1]),
            static_cast<float>(Vec[0] * Frame.SinAngle + Vec[2] * Frame.CosAngle)};
}

CelestialState ComputeCelestial(double Hour) {
    CelestialState State{};
    State.Sun = LocalToWorldSky(LocalSolarDirection(Hour, MidMayDeclination));
    State.Moon = LocalToWorldSky(LocalSolarDirection(Hour + 11.2, -0.6 * MidMayDeclination));
    State.Pole = LocalToWorldSky({0.0, std::sin(TokyoLatitude), -std::cos(TokyoLatitude)});
    State.SunElevation =
        static_cast<float>(Utils::RadToDeg(std::asin(std::clamp(static_cast<double>(State.Sun[1]), -1.0, 1.0))));
    State.MoonElevation =
        static_cast<float>(Utils::RadToDeg(std::asin(std::clamp(static_cast<double>(State.Moon[1]), -1.0, 1.0))));
    State.StarAngle = static_cast<float>(Hour / 24.0 * 2.0 * Pi);
    return State;
}

double AirMass(double ElevationDeg) {
    const double Clamped = std::max(ElevationDeg, -1.0);
    return 1.0 / (std::sin(Utils::DegToRad(std::max(Clamped, 0.0))) + 0.50572 * std::pow(Clamped + 6.07995, -1.6364));
}

Vec3 SunTransmittance(double ElevationDeg) {
    static constexpr double Rayleigh[3] = {5.802e-6 * 8000.0, 13.558e-6 * 8000.0, 33.1e-6 * 8000.0};
    static constexpr double Ozone[3] = {0.650e-6 * 25000.0 * 0.3, 1.881e-6 * 25000.0 * 0.3, 0.085e-6 * 25000.0 * 0.3};
    static constexpr double Mie = 3.996e-6 * 1.11 * 1200.0 * 2.5;

    auto Trans = [](double Elev, int Channel) {
        return std::exp(-(Rayleigh[Channel] + Mie + Ozone[Channel]) * AirMass(Elev));
    };
    const double Reference = Utils::RadToDeg(std::asin(static_cast<double>(GameSunDirection[1])));
    Vec3 Out{};
    for (int Channel = 0; Channel < 3; ++Channel) {
        Out[Channel] = static_cast<float>(Trans(ElevationDeg, Channel) / Trans(Reference, Channel));
    }
    return Out;
}

} // namespace SplatPortEngine::Mods::Atmosphere
