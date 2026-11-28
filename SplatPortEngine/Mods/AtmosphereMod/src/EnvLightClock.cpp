#include "EnvLightClock.hpp"
#include "Log.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace SplatPortEngine::Mods::Atmosphere {

float WeatherClockState::NextRandom() {
    Rng ^= Rng << 13;
    Rng ^= Rng >> 17;
    Rng ^= Rng << 5;
    return static_cast<float>(Rng & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

void AdvanceWeatherClock(WeatherClockState& Clock, const AtmosphereSettings& Settings) {
    const auto Now = std::chrono::steady_clock::now();
    double Dt = Clock.First ? 0.0 : std::chrono::duration<double>(Now - Clock.Last).count();
    Clock.Last = Now;
    Dt = std::clamp(Dt, 0.0, 0.25);

    if (Settings.TimeOfDay != Clock.TimeSetting || Settings.DayCycle != Clock.CycleSetting) {
        Clock.TimeSetting = Settings.TimeOfDay;
        Clock.CycleSetting = Settings.DayCycle;
        Clock.Hour = Settings.TimeOfDay / 60.0;
    }
    if (Settings.DayCycle) {
        Clock.Hour = std::fmod(Clock.Hour + Dt * 24.0 / (std::max(1, Settings.DayLength) * 60.0), 24.0);
    }
    if (Settings.RealTime) {
        const auto T = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm Local{};
#if defined(_WIN32)
        localtime_s(&Local, &T);
#else
        localtime_r(&T, &Local);
#endif
        Clock.Hour = Local.tm_hour + Local.tm_min / 60.0 + Local.tm_sec / 3600.0;
    }
    Clock.Seconds += Dt;

    constexpr int Clear = static_cast<int>(WeatherKind::Clear);
    constexpr int Cloudy = static_cast<int>(WeatherKind::Cloudy);
    constexpr int Rain = static_cast<int>(WeatherKind::Rain);
    constexpr int Storm = static_cast<int>(WeatherKind::Storm);
    constexpr int AfterRain = static_cast<int>(WeatherKind::AfterRain);
    constexpr int Live = static_cast<int>(WeatherKind::LiveWeather);

    int W = Settings.Weather;
    if (W == Live) {
        if (Clock.LiveUntil <= Clock.Seconds) {
            const float R = Clock.NextRandom();
            int Next = Clear;
            switch (Clock.Live) {
            case Clear: Next = R < 0.65f ? Cloudy : Clear; break;
            case Cloudy: Next = R < 0.55f ? Rain : R < 0.8f ? Cloudy : Clear; break;
            case Rain: Next = R < 0.3f ? Storm : AfterRain; break;
            case Storm: Next = R < 0.5f ? Rain : AfterRain; break;
            default: Next = Clear; break;
            }
            if (Clock.LiveUntil == 0.0) Next = Clear;
            const float Minutes = Next == Clear       ? 6.0f + 8.0f * Clock.NextRandom()
                                  : Next == Storm     ? 2.0f + 2.0f * Clock.NextRandom()
                                  : Next == AfterRain ? 5.0f + 5.0f * Clock.NextRandom()
                                                      : 3.0f + 4.0f * Clock.NextRandom();
            Clock.Live = Next;
            Clock.LiveUntil = Clock.Seconds + Minutes * 60.0;
        }
        W = Clock.Live;
    } else {
        Clock.LiveUntil = 0.0;
    }

    float Cloud = W == Clear ? 0.30f : W == AfterRain ? 0.36f : W == Cloudy ? 0.86f : W == Rain ? 0.97f : 1.0f;
    const float Overcast = (W == Clear || W == AfterRain) ? 0.0f : 1.0f;
    if (Settings.CloudAmount >= 0) Cloud = 0.05f + 0.93f * Settings.CloudAmount / 100.0f;
    const float TargetRain = (W == Rain || W == Storm) ? 1.0f : 0.0f;

    if (Clock.First) {
        Clock.Cloud = Cloud;
        Clock.Overcast = Overcast;
        Clock.Rain = TargetRain;
        Clock.Wet = TargetRain;
    }
    if (W != Clock.WeatherSetting) {
        if (W == AfterRain) Clock.Wet = 0.75f;
        Clock.WeatherSetting = W;
    }

    const float Alpha = static_cast<float>(1.0 - std::exp(-Dt / 12.0));
    Clock.Cloud += (Cloud - Clock.Cloud) * Alpha;
    Clock.Overcast += (Overcast - Clock.Overcast) * Alpha;
    Clock.Rain +=
        ((Clock.Overcast > 0.7f ? TargetRain : 0.0f) - Clock.Rain) * static_cast<float>(1.0 - std::exp(-Dt / 5.0));
    const float Dry = (W == AfterRain) ? 1200.0f : 240.0f;
    Clock.Wet =
        std::clamp(Clock.Wet + static_cast<float>(Dt) * (Clock.Rain / 40.0f - (1.0f - Clock.Rain) / Dry), 0.0f, 1.0f);

    if (W == Storm && Clock.Rain > 0.6f) {
        if (Clock.Seconds >= Clock.NextStrike) {
            Clock.StrikeAt = Clock.Seconds;
            Clock.NextStrike = Clock.Seconds + 4.0 + 12.0 * Clock.NextRandom();
            Clock.BoltAzimuth = Clock.NextRandom() * 6.2831853f;
            Clock.BoltSeed = Clock.NextRandom() * 100.0f;
        }
    } else {
        Clock.NextStrike = Clock.Seconds + 3.0;
    }

    const double Elapsed = Clock.Seconds - Clock.StrikeAt;
    float Flash = 0.0f;
    if (Elapsed >= 0.0 && Elapsed < 1.2) {
        const double Flickers[3] = {0.0, 0.11, 0.27};
        for (double Offset : Flickers) {
            if (Elapsed >= Offset) {
                Flash = std::max(
                    Flash, static_cast<float>(std::exp(-(Elapsed - Offset) * 14.0) * (Offset == 0.0 ? 1.0 : 0.75)));
            }
        }
    }
    static const bool LightningTest = GetEnvFlag("SPLATPORT_LIGHTNING_TEST", false);
    if (LightningTest && W == Storm) {
        Flash = 1.0f;
        Clock.BoltAzimuth = 1.0f;
        Clock.BoltSeed = 7.0f;
    }
    Clock.Flash = Flash;
    Clock.First = false;
}

} // namespace SplatPortEngine::Mods::Atmosphere
