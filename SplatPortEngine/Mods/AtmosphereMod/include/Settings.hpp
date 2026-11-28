#pragma once

#include <array>
#include <atomic>
#include <string>
#include <string_view>

namespace SplatPortEngine::Mods::Atmosphere {

enum class ShaderQuality : int {
    Off = 0,
    Low = 1,
    Balanced = 2,
    High = 3,
    Count = 4,
};

enum class WeatherKind : int {
    Clear = 0,
    Cloudy = 1,
    Rain = 2,
    Storm = 3,
    AfterRain = 4,
    LiveWeather = 5,
    Count = 6,
};

enum class PresetKind : int {
    Original = 0,
    Balanced = 1,
    Realistic = 2,
    Cinematic = 3,
    Count = 4,
};

struct PictureLook {
    bool Saved{false};
    std::array<int, 13> Values{};
};

struct AtmosphereSettings {
    int Quality{static_cast<int>(ShaderQuality::Balanced)};
    int Weather{static_cast<int>(WeatherKind::Clear)};
    int TimeOfDay{13 * 60};
    bool DayCycle{false};
    int DayLength{24};
    bool RealTime{false};

    bool Clouds{true};
    int CloudAmount{-1};
    int WindDirection{0};
    int CloudSpeed{100};
    bool BigCloud{true};
    int CumulusAmount{-1};

    int Fog{0};
    int Saturation{100};
    int Contrast{100};
    int Exposure{0};
    int Gamma{100};
    int ShadowLift{0};
    int HighlightSoftness{0};
    int Sharpness{100};
    int Clarity{100};
    int WhiteBalance{0};
    int Vignette{0};
    int FocusBlur{0};

    bool SunRays{true};
    int Bloom{25};
    bool Antialiasing{true};
    bool MotionBlur{true};
    bool RealisticLook{true};
    bool FilmLook{true};
    bool CameraMotion{false};
    int SwayStrength{100};
    bool CinemaMode{false};

    std::array<PictureLook, 3> Looks{};
};

class SettingsStore {
public:
    static void Load(const std::string& ModsDir);
    static AtmosphereSettings Get();
    static void Set(const AtmosphereSettings& Next);
    static int ActiveShaderQuality();

    static void Normalize(AtmosphereSettings& Value);
    static void ApplyDayDefaults(AtmosphereSettings& Value);
    static void ApplyPreset(AtmosphereSettings& Value, PresetKind Preset);
    static int DetectPreset(const AtmosphereSettings& Value);
    static void ResetPicture(AtmosphereSettings& Value);

    static bool SaveLook(AtmosphereSettings& Value, int Slot);
    static bool LoadLook(AtmosphereSettings& Value, int Slot);
    static std::string EncodeLook(const PictureLook& Look);
    static bool DecodeLook(std::string_view Text, PictureLook& Out);
};

bool LoadSettingsIni(const std::string& Path, AtmosphereSettings& Out);
void SaveSettingsIni(const std::string& Path, const AtmosphereSettings& Value);

} // namespace SplatPortEngine::Mods::Atmosphere
