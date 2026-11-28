#include "EnvLight.hpp"
#include "EnvLightClock.hpp"
#include "EnvLightDriverState.hpp"
#include "Log.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <cmath>

namespace SplatPortEngine::Mods::Atmosphere {

static Vec3 MixVec(const Vec3& A, const Vec3& B, float T) {
    return {Utils::Lerp(A[0], B[0], T), Utils::Lerp(A[1], B[1], T), Utils::Lerp(A[2], B[2], T)};
}
static Vec3 MulVec(const Vec3& A, const Vec3& B) {
    return {A[0] * B[0], A[1] * B[1], A[2] * B[2]};
}
static Vec3 ScaleVec(const Vec3& A, float S) {
    return {A[0] * S, A[1] * S, A[2] * S};
}
static float Luma(const Vec3& C) {
    return 0.2126f * C[0] + 0.7152f * C[1] + 0.0722f * C[2];
}

static Vec3 RotateRodrigues(const Vec3& A, const Vec3& B, const Vec3& V) {
    const Vec3 K = Utils::Cross3(A.data(), B.data());
    const float S = Utils::Length3(K.data());
    const float C = Utils::Dot3(A.data(), B.data());
    if (S < 1e-6f) return C > 0.0f ? V : ScaleVec(V, -1.0f);
    const Vec3 U = ScaleVec(K, 1.0f / S);
    const Vec3 Uxv = Utils::Cross3(U.data(), V.data());
    const float Uv = Utils::Dot3(U.data(), V.data());
    return {V[0] * C + Uxv[0] * S + U[0] * Uv * (1.0f - C), V[1] * C + Uxv[1] * S + U[1] * Uv * (1.0f - C),
            V[2] * C + Uxv[2] * S + U[2] * Uv * (1.0f - C)};
}

void DriveEnvLights(uint8_t* Mem, EnvDriverState& Driver, const CelestialState& Sky, float Overcast, float Rain,
                    float Flash, float& LampsOut, bool Plaza) {
    static const bool FadeOn = GetEnvFlag("SPLATPORT_LIGHT_FADE", true);
    Driver.Fade = FadeOn ? std::min(1.0f, Driver.Fade + 1.0f / 90.0f) : 1.0f;
    const float Fd = Driver.Fade;
    auto Lerp = [Fd](float A, float B) { return Utils::Lerp(A, B, Fd); };

    const float Elev = Sky.SunElevation;
    const float WeatherDirect = (1.0f - 0.78f * Overcast) * (1.0f - 0.5f * Rain);
    const float SunK = Smoothstep(-2.5f, 3.0f, Elev);
    const float MoonK = Smoothstep(-3.0f, -9.0f, Elev) * Smoothstep(-2.0f, 8.0f, Sky.MoonElevation);
    const bool Moonlit = Elev < -3.0f;
    Vec3 Light = Moonlit ? Sky.Moon : Sky.Sun;

    static const float MinDeg = GetEnvFloat("SPLATPORT_SHADOW_MIN_ELEVATION", 14.0f);
    const float MinY = std::sin(Utils::DegToRad(MinDeg));
    if (Light[1] < MinY) {
        const float Horiz = std::sqrt(std::max(Light[0] * Light[0] + Light[2] * Light[2], 1e-6f));
        const float Scale = std::sqrt(1.0f - MinY * MinY) / Horiz;
        Light = {Light[0] * Scale, MinY, Light[2] * Scale};
    }

    Vec3 Color{};
    float Intensity = 0.0f;
    if (!Moonlit) {
        const Vec3 T = SunTransmittance(Elev);
        Color = {std::min(T[0], 1.15f), std::min(T[1], 1.15f), std::min(T[2], 1.15f)};
        const float Y = std::max(Luma(Color), 1e-3f);
        const Vec3 GoldenWhite{1.08f * Y, 0.96f * Y, 0.78f * Y};
        Color = MixVec(Color, GoldenWhite, 0.6f * (1.0f - Smoothstep(12.0f, 35.0f, Elev)));
        Intensity = SunK * WeatherDirect * (1.0f + 0.6f * (1.0f - Smoothstep(6.0f, 28.0f, Elev))) * 1.15f;
    } else {
        Color = {0.55f, 0.66f, 1.0f};
        Intensity = 0.2f * MoonK * WeatherDirect;
    }

    if (Fd < 1.0f) {
        Vec3 Mixed = MixVec(GameSunDirection, Light, Fd);
        if (Utils::Normalize3(Mixed.data(), 1e-4f)) Light = Mixed;
    }

    const float MovedDeg =
        Utils::RadToDeg(std::acos(std::clamp(Utils::Dot3(Light.data(), Driver.AppliedLight.data()), -1.0f, 1.0f)));
    const bool Turn = !Driver.Applied || MovedDeg > 0.2f;
    if (Turn) Driver.AppliedLight = Light;

    for (auto& L : Driver.Lights) {
        if (Turn) Driver.PutVec3(Mem, L.Dir, RotateRodrigues(GameSunDirection, Driver.AppliedLight, L.Dir0));
        WriteGuestFloat(Mem, L.Intensity.At + 12u, L.Intensity0 * Lerp(1.0f, Intensity));
        Driver.PutVec3(Mem, L.Diffuse, MixVec(L.Diffuse0, MulVec(L.Diffuse0, Color), Fd));
        Driver.PutVec3(Mem, L.Specular, MixVec(L.Specular0, MulVec(L.Specular0, Color), Fd));
        if (L.Backside.At) {
            const float Rim =
                Moonlit ? 0.0f : Smoothstep(25.0f, 4.0f, Elev) * Smoothstep(-2.0f, 2.0f, Elev) * WeatherDirect;
            Driver.PutVec3(
                Mem, L.Backside,
                MixVec(L.Backside0, EnvLightEngine::BacklightColor(L.Backside0, Color, Moonlit, MoonK, Rim), Fd));
        }
    }
    if (Turn && Driver.Found.Shadow) WriteGuestByte(Mem, Driver.Found.Shadow + 0x47Cu, 1u);

    const EnvElevationKey Key = KeyAtElevation(Elev);
    const EnvElevationKey& Day = DayReferenceKey();
    auto Desaturate = [](const Vec3& C, float T) {
        const float Y = Luma(C);
        return MixVec(C, Vec3{Y * 1.02f, Y * 1.04f, Y * 1.08f}, T);
    };
    static const float AmbientScale = GetEnvFloat("SPLATPORT_ENV_AMBIENT_SCALE", 1.0f);

    for (auto& H : Driver.Hemis) {
        Vec3 SkyC{}, GroundC{};
        float Val = 0.0f;
        if (H.Object->Name == "Amb" && (!Driver.Main || H.Object->Group == Driver.Main->Object->Group)) {
            SkyC = Key.Sky;
            GroundC = Key.Ground;
            Val = Key.Intensity;
        } else {
            auto Ratio = [](const Vec3& A, const Vec3& B) {
                return Vec3{A[0] / std::max(B[0], 1e-3f), A[1] / std::max(B[1], 1e-3f), A[2] / std::max(B[2], 1e-3f)};
            };
            SkyC = MulVec(H.Sky0, Ratio(Key.Sky, Day.Sky));
            GroundC = MulVec(H.Ground0, Ratio(Key.Ground, Day.Ground));
            Val = H.Intensity0 * Key.Intensity / std::max(Day.Intensity, 1e-3f);
            const float Night = Smoothstep(4.0f, -6.0f, Elev);
            SkyC = MixVec(SkyC, EnvLightEngine::AmbientFromEnvironment(H.Sky0, Day.Sky, Key.Sky), Night);
            GroundC = MixVec(GroundC, EnvLightEngine::AmbientFromEnvironment(H.Ground0, Day.Ground, Key.Ground), Night);
        }
        SkyC = Desaturate(SkyC, 0.75f * Overcast);
        GroundC = Desaturate(GroundC, 0.45f * Overcast);
        Val *= 1.0f + 0.3f * Overcast * Smoothstep(-4.0f, 10.0f, Elev);
        Val *= 1.0f + (AmbientScale - 1.0f) * Smoothstep(-2.0f, 12.0f, Elev) * (1.0f - Overcast);
        if (Flash > 0.0f) {
            SkyC = MixVec(SkyC, Vec3{0.75f, 0.82f, 1.0f}, Flash * 0.8f);
            Val *= 1.0f + 2.5f * Flash;
        }
        Driver.PutVec3(Mem, H.Sky, MixVec(H.Sky0, SkyC, Fd));
        Driver.PutVec3(Mem, H.Ground, MixVec(H.Ground0, GroundC, Fd));
        WriteGuestFloat(Mem, H.Intensity.At + 12u, Lerp(H.Intensity0, Val));
    }

    for (auto& F : Driver.Fogs) {
        if (!Plaza) continue;
        Vec3 C = F.Object->Name == "FogTPS" ? Key.Fog
                                            : MulVec(F.Color0, Vec3{Key.Fog[0] / std::max(Day.Fog[0], 1e-3f),
                                                                    Key.Fog[1] / std::max(Day.Fog[1], 1e-3f),
                                                                    Key.Fog[2] / std::max(Day.Fog[2], 1e-3f)});
        const float Daylight = Smoothstep(-8.0f, 12.0f, Elev);
        C = MixVec(C, ScaleVec(Vec3{0.52f, 0.55f, 0.60f}, 0.15f + 0.85f * Daylight), 0.65f * Overcast);
        const float Closer = 1.0f - 0.45f * Overcast - 0.2f * Rain;
        const float Farther = 1.0f - 0.4f * Overcast - 0.3f * Rain;
        const float S = F.Object->Name == "FogTPS" ? Key.FogStart : F.Start0;
        const float E = F.Object->Name == "FogTPS" ? Key.FogEnd : F.End0;
        Driver.PutVec3(Mem, F.Color, MixVec(F.Color0, C, Fd));
        WriteGuestFloat(
            Mem, F.Color.At + 24u,
            Lerp(F.Alpha0, F.Object->Name == "FogTPS" ? std::min(1.0f, Key.FogAlpha + 0.12f * Overcast) : F.Alpha0));
        WriteGuestFloat(Mem, F.Start.At + 12u, Lerp(F.Start0, S * Closer));
        WriteGuestFloat(Mem, F.End.At + 12u, Lerp(F.End0, E * Farther));
    }

    const float Lamps = std::max(Smoothstep(4.0f, -5.0f, Elev), 0.45f * Overcast * (0.5f + 0.5f * Rain)) * Fd;
    LampsOut = Lamps;
    float LampCeiling = 0.0f;
    for (const auto& Lp : Driver.Lamps) {
        if (Lp.Enable0) LampCeiling = std::max(LampCeiling, Lp.Intensity0);
    }
    for (auto& Lp : Driver.Lamps) {
        WriteGuestByte(Mem, Lp.Enable.At + 12u,
                       (Lp.Enable0 || (Lamps > 0.15f && Lp.Intensity0 > 0.0f && LampCeiling > 0.0f)) ? 1u : 0u);
        WriteGuestFloat(Mem, Lp.Intensity.At + 12u,
                        EnvLightEngine::NightLampIntensity(Lp.Intensity0, Lp.Enable0, Lamps, LampCeiling));
    }
    for (size_t I = 0; I < Driver.Bakes.size(); ++I) {
        WriteGuestFloat(Mem, Driver.Bakes[I].At + 12u, Driver.Bake0[I] + (1.0f - Driver.Bake0[I]) * Lamps);
    }
    if (Driver.HasBloom) {
        WriteGuestByte(Mem, Driver.Bloom.Enable.At + 12u, (Driver.Bloom.Enable0 || Lamps > 0.05f) ? 1u : 0u);
        WriteGuestFloat(Mem, Driver.Bloom.Intensity.At + 12u,
                        Driver.Bloom.Enable0 ? Driver.Bloom.Intensity0 : 1.4f * Lamps);
    }
    for (auto& Fl : Driver.Flares) {
        WriteGuestByte(Mem, Fl.first.At + 12u,
                       (Fl.second && !Moonlit && SunK * WeatherDirect > 0.25f && Elev > 20.0f) ? 1u : 0u);
    }
    Driver.Applied = true;
}

} // namespace SplatPortEngine::Mods::Atmosphere
