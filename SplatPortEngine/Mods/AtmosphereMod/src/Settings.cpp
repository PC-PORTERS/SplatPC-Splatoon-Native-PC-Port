#include "Settings.hpp"
#include "Log.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

namespace SplatPortEngine::Mods::Atmosphere {

static std::mutex SettingsMutex;
static AtmosphereSettings CurrentSettings{};
static std::atomic<int> AtomicQuality{static_cast<int>(ShaderQuality::Balanced)};
static std::string IniFilePath;

void SettingsStore::ApplyDayDefaults(AtmosphereSettings& Value) {
    Value.Weather = static_cast<int>(WeatherKind::Clear);
    Value.TimeOfDay = 13 * 60;
    Value.DayCycle = false;
    Value.RealTime = false;
    Value.CloudAmount = -1;
    Value.Fog = 0;
}

void SettingsStore::ApplyPreset(AtmosphereSettings& Value, PresetKind Preset) {
    if (Preset == PresetKind::Original) {
        Value.Quality = static_cast<int>(ShaderQuality::Off);
        return;
    }

    if (Value.Quality == static_cast<int>(ShaderQuality::Off)) ApplyDayDefaults(Value);

    Value.Quality = static_cast<int>(Preset == PresetKind::Balanced ? ShaderQuality::Balanced : ShaderQuality::High);
    Value.Clouds = Value.BigCloud = Value.SunRays = Value.RealisticLook = true;
    Value.Antialiasing = Value.FilmLook = Value.MotionBlur = true;
    Value.Bloom = Preset == PresetKind::Cinematic ? 35 : 25;
    Value.CinemaMode = Value.CameraMotion = (Preset == PresetKind::Cinematic);
    Value.FocusBlur = Preset == PresetKind::Cinematic ? 40 : 0;
}

int SettingsStore::DetectPreset(const AtmosphereSettings& Value) {
    for (int Index = 0; Index < static_cast<int>(PresetKind::Count); ++Index) {
        AtmosphereSettings Test = Value;
        ApplyPreset(Test, static_cast<PresetKind>(Index));
        if (Test.Quality == Value.Quality && Test.Clouds == Value.Clouds && Test.BigCloud == Value.BigCloud &&
            Test.SunRays == Value.SunRays && Test.RealisticLook == Value.RealisticLook &&
            Test.Antialiasing == Value.Antialiasing && Test.FilmLook == Value.FilmLook &&
            Test.MotionBlur == Value.MotionBlur && Test.Bloom == Value.Bloom && Test.CinemaMode == Value.CinemaMode &&
            Test.CameraMotion == Value.CameraMotion &&
            (Index == static_cast<int>(PresetKind::Original) || Test.FocusBlur == Value.FocusBlur)) {
            return Index;
        }
    }
    return -1;
}

void SettingsStore::ResetPicture(AtmosphereSettings& Value) {
    Value.Saturation = 100;
    Value.Contrast = 100;
    Value.Exposure = 0;
    Value.Fog = 0;
    Value.WhiteBalance = 0;
    Value.Vignette = 0;
    Value.Gamma = 100;
    Value.ShadowLift = 0;
    Value.HighlightSoftness = 0;
    Value.Sharpness = 100;
    Value.Clarity = 100;
}

void SettingsStore::Normalize(AtmosphereSettings& Value) {
    Value.Quality = std::clamp(Value.Quality, 0, static_cast<int>(ShaderQuality::Count) - 1);
    Value.Weather = std::clamp(Value.Weather, 0, static_cast<int>(WeatherKind::Count) - 1);
    Value.TimeOfDay = std::clamp(Value.TimeOfDay, 0, 23 * 60 + 59);
    Value.DayLength = std::clamp(Value.DayLength, 5, 120);
    if (Value.CloudAmount >= 0) Value.CloudAmount = std::clamp(Value.CloudAmount, 0, 100);
    if (Value.CumulusAmount >= 0) Value.CumulusAmount = std::clamp(Value.CumulusAmount, 0, 100);
    Value.WindDirection = std::clamp(Value.WindDirection, 0, 345);
    Value.CloudSpeed = std::clamp(Value.CloudSpeed, 0, 400);
    Value.Fog = std::clamp(Value.Fog, 0, 100);
    Value.Saturation = std::clamp(Value.Saturation, 0, 200);
    Value.Contrast = std::clamp(Value.Contrast, 50, 150);
    Value.Exposure = std::clamp(Value.Exposure, -8, 8);
    Value.Gamma = std::clamp(Value.Gamma, 50, 150);
    Value.ShadowLift = std::clamp(Value.ShadowLift, -25, 25);
    Value.HighlightSoftness = std::clamp(Value.HighlightSoftness, 0, 100);
    Value.Sharpness = std::clamp(Value.Sharpness, 0, 200);
    Value.Clarity = std::clamp(Value.Clarity, 0, 200);
    Value.WhiteBalance = std::clamp(Value.WhiteBalance, -50, 50);
    Value.Vignette = std::clamp(Value.Vignette, 0, 100);
    Value.FocusBlur = std::clamp(Value.FocusBlur, 0, 100);
    Value.Bloom = std::clamp(Value.Bloom, 0, 100);
    Value.SwayStrength = std::clamp(Value.SwayStrength, 25, 300);
}

std::string SettingsStore::EncodeLook(const PictureLook& Look) {
    if (!Look.Saved) return "";
    std::string Out;
    for (size_t Index = 0; Index < Look.Values.size(); ++Index) {
        if (Index > 0) Out += ",";
        Out += std::to_string(Look.Values[Index]);
    }
    return Out;
}

bool SettingsStore::DecodeLook(std::string_view Text, PictureLook& Out) {
    Out = {};
    if (Text.empty()) return false;
    std::array<int, 13> Parsed{};
    size_t Count = 0;
    size_t Pos = 0;
    while (Pos <= Text.size() && Count < Parsed.size()) {
        const size_t Next = Text.find(',', Pos);
        const std::string Token(Text.substr(Pos, Next == std::string_view::npos ? Text.size() - Pos : Next - Pos));
        if (Token.empty()) return false;
        Parsed[Count++] = std::atoi(Token.c_str());
        if (Next == std::string_view::npos) break;
        Pos = Next + 1;
    }
    if (Count != Parsed.size()) return false;
    Out.Saved = true;
    Out.Values = Parsed;
    return true;
}

bool SettingsStore::SaveLook(AtmosphereSettings& Value, int Slot) {
    if (Slot < 0 || Slot >= 3) return false;
    Value.Looks[Slot].Saved = true;
    Value.Looks[Slot].Values = {Value.Saturation,        Value.Contrast,  Value.Exposure, Value.Fog,
                                Value.WhiteBalance,      Value.Vignette,  Value.Gamma,    Value.ShadowLift,
                                Value.HighlightSoftness, Value.Sharpness, Value.Clarity,  Value.Bloom,
                                Value.FocusBlur};
    return true;
}

bool SettingsStore::LoadLook(AtmosphereSettings& Value, int Slot) {
    if (Slot < 0 || Slot >= 3 || !Value.Looks[Slot].Saved) return false;
    const auto& V = Value.Looks[Slot].Values;
    Value.Saturation = V[0];
    Value.Contrast = V[1];
    Value.Exposure = V[2];
    Value.Fog = V[3];
    Value.WhiteBalance = V[4];
    Value.Vignette = V[5];
    Value.Gamma = V[6];
    Value.ShadowLift = V[7];
    Value.HighlightSoftness = V[8];
    Value.Sharpness = V[9];
    Value.Clarity = V[10];
    Value.Bloom = V[11];
    Value.FocusBlur = V[12];
    Normalize(Value);
    return true;
}

void SettingsStore::Load(const std::string& ModsDir) {
    std::lock_guard Lock(SettingsMutex);
    IniFilePath =
        ModsDir.empty() ? "AtmosphereMod.ini" : (std::filesystem::path(ModsDir) / "AtmosphereMod.ini").string();
    AtmosphereSettings Loaded{};
    LoadSettingsIni(IniFilePath, Loaded);
    Normalize(Loaded);
    CurrentSettings = Loaded;
    AtomicQuality.store(Loaded.Quality, std::memory_order_relaxed);
}

AtmosphereSettings SettingsStore::Get() {
    std::lock_guard Lock(SettingsMutex);
    return CurrentSettings;
}

void SettingsStore::Set(const AtmosphereSettings& Next) {
    AtmosphereSettings Normalized = Next;
    Normalize(Normalized);
    std::lock_guard Lock(SettingsMutex);
    CurrentSettings = Normalized;
    AtomicQuality.store(Normalized.Quality, std::memory_order_relaxed);
    SaveSettingsIni(IniFilePath, Normalized);
}

int SettingsStore::ActiveShaderQuality() {
    return AtomicQuality.load(std::memory_order_relaxed);
}

} // namespace SplatPortEngine::Mods::Atmosphere
