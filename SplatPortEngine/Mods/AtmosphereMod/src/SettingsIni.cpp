#include "Settings.hpp"

#include <cstdlib>
#include <fstream>

namespace SplatPortEngine::Mods::Atmosphere {

static void ParseIniLine(AtmosphereSettings& Value, const std::string& Key, const std::string& Val) {
    const int IntVal = std::atoi(Val.c_str());
    const bool BoolVal = IntVal != 0;
    if (Key == "quality")
        Value.Quality = IntVal;
    else if (Key == "weather")
        Value.Weather = IntVal;
    else if (Key == "time_of_day")
        Value.TimeOfDay = IntVal;
    else if (Key == "day_cycle")
        Value.DayCycle = BoolVal;
    else if (Key == "day_length")
        Value.DayLength = IntVal;
    else if (Key == "real_time")
        Value.RealTime = BoolVal;
    else if (Key == "clouds")
        Value.Clouds = BoolVal;
    else if (Key == "cloud_amount")
        Value.CloudAmount = IntVal;
    else if (Key == "wind_direction")
        Value.WindDirection = IntVal;
    else if (Key == "cloud_speed")
        Value.CloudSpeed = IntVal;
    else if (Key == "big_cloud")
        Value.BigCloud = BoolVal;
    else if (Key == "cumulus_amount")
        Value.CumulusAmount = IntVal;
    else if (Key == "fog")
        Value.Fog = IntVal;
    else if (Key == "saturation")
        Value.Saturation = IntVal;
    else if (Key == "contrast")
        Value.Contrast = IntVal;
    else if (Key == "exposure")
        Value.Exposure = IntVal;
    else if (Key == "gamma")
        Value.Gamma = IntVal;
    else if (Key == "shadow_lift")
        Value.ShadowLift = IntVal;
    else if (Key == "highlight_softness")
        Value.HighlightSoftness = IntVal;
    else if (Key == "sharpness")
        Value.Sharpness = IntVal;
    else if (Key == "clarity")
        Value.Clarity = IntVal;
    else if (Key == "white_balance")
        Value.WhiteBalance = IntVal;
    else if (Key == "vignette")
        Value.Vignette = IntVal;
    else if (Key == "focus_blur")
        Value.FocusBlur = IntVal;
    else if (Key == "sun_rays")
        Value.SunRays = BoolVal;
    else if (Key == "bloom")
        Value.Bloom = IntVal;
    else if (Key == "antialiasing")
        Value.Antialiasing = BoolVal;
    else if (Key == "motion_blur")
        Value.MotionBlur = BoolVal;
    else if (Key == "realistic_look")
        Value.RealisticLook = BoolVal;
    else if (Key == "film_look")
        Value.FilmLook = BoolVal;
    else if (Key == "camera_motion")
        Value.CameraMotion = BoolVal;
    else if (Key == "sway_strength")
        Value.SwayStrength = IntVal;
    else if (Key == "cinema_mode")
        Value.CinemaMode = BoolVal;
    else if (Key == "look0")
        SettingsStore::DecodeLook(Val, Value.Looks[0]);
    else if (Key == "look1")
        SettingsStore::DecodeLook(Val, Value.Looks[1]);
    else if (Key == "look2")
        SettingsStore::DecodeLook(Val, Value.Looks[2]);
}

bool LoadSettingsIni(const std::string& Path, AtmosphereSettings& Out) {
    std::ifstream In(Path);
    if (!In) return false;
    std::string Line;
    while (std::getline(In, Line)) {
        const size_t Eq = Line.find('=');
        if (Eq == std::string::npos) continue;
        ParseIniLine(Out, Line.substr(0, Eq), Line.substr(Eq + 1));
    }
    return true;
}

void SaveSettingsIni(const std::string& Path, const AtmosphereSettings& V) {
    if (Path.empty()) return;
    std::ofstream Out(Path, std::ios::trunc);
    if (!Out) return;
    Out << "quality=" << V.Quality << "\nweather=" << V.Weather << "\ntime_of_day=" << V.TimeOfDay
        << "\nday_cycle=" << int(V.DayCycle) << "\nday_length=" << V.DayLength << "\nreal_time=" << int(V.RealTime)
        << "\nclouds=" << int(V.Clouds) << "\ncloud_amount=" << V.CloudAmount << "\nwind_direction=" << V.WindDirection
        << "\ncloud_speed=" << V.CloudSpeed << "\nbig_cloud=" << int(V.BigCloud)
        << "\ncumulus_amount=" << V.CumulusAmount << "\nfog=" << V.Fog << "\nsaturation=" << V.Saturation
        << "\ncontrast=" << V.Contrast << "\nexposure=" << V.Exposure << "\ngamma=" << V.Gamma
        << "\nshadow_lift=" << V.ShadowLift << "\nhighlight_softness=" << V.HighlightSoftness
        << "\nsharpness=" << V.Sharpness << "\nclarity=" << V.Clarity << "\nwhite_balance=" << V.WhiteBalance
        << "\nvignette=" << V.Vignette << "\nfocus_blur=" << V.FocusBlur << "\nsun_rays=" << int(V.SunRays)
        << "\nbloom=" << V.Bloom << "\nantialiasing=" << int(V.Antialiasing) << "\nmotion_blur=" << int(V.MotionBlur)
        << "\nrealistic_look=" << int(V.RealisticLook) << "\nfilm_look=" << int(V.FilmLook)
        << "\ncamera_motion=" << int(V.CameraMotion) << "\nsway_strength=" << V.SwayStrength
        << "\ncinema_mode=" << int(V.CinemaMode) << "\n";
    for (int I = 0; I < 3; ++I) {
        if (V.Looks[I].Saved) Out << "look" << I << "=" << SettingsStore::EncodeLook(V.Looks[I]) << "\n";
    }
}

} // namespace SplatPortEngine::Mods::Atmosphere
