#include "Core/Settings.hpp"
#include "Core/Paths.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>

namespace SplatPortEngine::Runtime::Settings::Detail {

const char* const ActionKeys[ActionCount] = {
    "a",  "b",    "x",    "y",     "l",       "r",       "zl",      "zr",        "plus",      "minus",     "home",
    "up", "down", "left", "right", "stick_l", "stick_r", "move_up", "move_down", "move_left", "move_right"};

const char* const ResolutionNames[static_cast<int>(Resolution::Count)] = {"720p", "1080p", "1440p", "native"};

std::mutex& Lock() {
    static std::mutex M;
    return M;
}

Values& StoredValues() {
    static Values V;
    return V;
}

int& StoredActiveResolution() {
    static int R = 0;
    return R;
}

static bool IsOwnedKey(const std::string& Key) {
    static constexpr const char* Owned[] = {"resolution",
                                            "frame_rate",
                                            "fps120",
                                            "gsync",
                                            "fullscreen",
                                            "borderless",
                                            "rumble",
                                            "fps_overlay",
                                            "confirm_quit",
                                            "simple_overlay",
                                            "imgui_scale",
                                            "gyro",
                                            "gyro_sensitivity",
                                            "gyro_invert_pitch",
                                            "mouse_sensitivity",
                                            "mouse_direct",
                                            "disable_auto_pitch",
                                            "volume",
                                            "camera_fov",
                                            "camera_distance",
                                            "camera_height",
                                            "bindings"};
    for (const char* Name : Owned) {
        if (Key == Name) return true;
    }
    for (int I = 0; I < ActionCount; ++I) {
        if (Key == std::string("key_") + ActionKeys[I] || Key == std::string("pad_") + ActionKeys[I]) return true;
    }
    return false;
}

static std::string ReadForeignLines() {
    std::string Kept;
    std::ifstream In(ResolveSettingsPath());
    for (std::string Line; In && std::getline(In, Line);) {
        while (!Line.empty() && (Line.back() == '\r' || Line.back() == '\n')) Line.pop_back();
        const size_t Eq = Line.find('=');
        if (Line.empty() || Line[0] == '#' || Eq == std::string::npos) continue;
        if (!IsOwnedKey(Line.substr(0, Eq))) Kept += Line + '\n';
    }
    return Kept;
}

void WriteIni(const Values& V) {
    const std::string Foreign = ReadForeignLines();
    std::ofstream Out(ResolveSettingsPath(), std::ios::trunc);
    if (!Out) return;
    Out << "# Splatoon PC port settings\n"
        << "resolution=" << ResolutionNames[V.ResolutionIndex] << "\n"
        << "frame_rate=" << V.FrameRate << "\n"
        << "gsync=" << V.Gsync << "\n"
        << "fullscreen=" << V.Fullscreen << "\n"
        << "borderless=" << V.Borderless << "\n"
        << "rumble=" << V.Rumble << "\n"
        << "fps_overlay=" << V.FpsOverlay << "\n"
        << "simple_overlay=" << V.SimpleOverlay << "\n"
        << "imgui_scale=" << V.ImGuiScale << "\n"
        << "confirm_quit=" << V.ConfirmQuit << "\n"
        << "gyro=" << V.Gyro << "\n"
        << "gyro_sensitivity=" << V.GyroSensitivity << "\n"
        << "gyro_invert_pitch=" << V.GyroInvertPitch << "\n"
        << "mouse_sensitivity=" << V.MouseSensitivity << "\n"
        << "mouse_direct=" << V.MouseDirect << "\n"
        << "disable_auto_pitch=" << V.DisableAutoPitch << "\n"
        << "volume=" << V.Volume << "\n"
        << "camera_fov=" << V.CameraFov << "\n"
        << "camera_distance=" << V.CameraDistance << "\n"
        << "camera_height=" << V.CameraHeight << "\n"
        << "bindings=2\n";
    for (int I = 0; I < ActionCount; ++I) {
        Out << "key_" << ActionKeys[I] << "=" << V.Keys[I] << "\n"
            << "pad_" << ActionKeys[I] << "=" << V.Pad[I] << "\n";
    }
    Out << Foreign;
}

void ApplyIniFile(Values& V, int& BindingsVersion, bool& SawFrameRate) {
    bool LegacyFps120 = false;
    std::ifstream In(ResolveSettingsPath());
    for (std::string Line; In && std::getline(In, Line);) {
        while (!Line.empty() && (Line.back() == '\r' || Line.back() == '\n')) Line.pop_back();
        const size_t Eq = Line.find('=');
        if (Line.empty() || Line[0] == '#' || Eq == std::string::npos) continue;
        const std::string Key = Line.substr(0, Eq), Val = Line.substr(Eq + 1);
        const int Num = std::atoi(Val.c_str());
        if (Key == "resolution") {
            for (int I = 0; I < static_cast<int>(Resolution::Count); ++I)
                if (Val == ResolutionNames[I]) V.ResolutionIndex = I;
        } else if (Key == "fps120")
            LegacyFps120 = Num != 0;
        else if (Key == "frame_rate") {
            V.FrameRate = Num;
            SawFrameRate = true;
        } else if (Key == "gsync")
            V.Gsync = Num != 0;
        else if (Key == "fullscreen")
            V.Fullscreen = Num != 0;
        else if (Key == "borderless")
            V.Borderless = Num != 0;
        else if (Key == "rumble")
            V.Rumble = Num != 0;
        else if (Key == "fps_overlay")
            V.FpsOverlay = Num != 0;
        else if (Key == "simple_overlay")
            V.SimpleOverlay = Num != 0;
        else if (Key == "imgui_scale") {
            const float Parsed = std::strtof(Val.c_str(), nullptr);
            if (std::isfinite(Parsed) && Parsed > 0.0f) V.ImGuiScale = std::clamp(Parsed, 0.5f, 3.0f);
        } else if (Key == "confirm_quit")
            V.ConfirmQuit = Num != 0;
        else if (Key == "gyro")
            V.Gyro = Num != 0;
        else if (Key == "gyro_sensitivity")
            V.GyroSensitivity = Num;
        else if (Key == "gyro_invert_pitch")
            V.GyroInvertPitch = Num != 0;
        else if (Key == "mouse_sensitivity")
            V.MouseSensitivity = Num;
        else if (Key == "mouse_direct")
            V.MouseDirect = Num != 0;
        else if (Key == "disable_auto_pitch")
            V.DisableAutoPitch = Num != 0;
        else if (Key == "volume")
            V.Volume = Num;
        else if (Key == "camera_fov")
            V.CameraFov = Num;
        else if (Key == "camera_distance")
            V.CameraDistance = Num;
        else if (Key == "camera_height")
            V.CameraHeight = Num;
        else if (Key == "bindings")
            BindingsVersion = Num;
        else {
            for (int I = 0; I < ActionCount; ++I) {
                if (Key == std::string("key_") + ActionKeys[I]) V.Keys[I] = Num;
                if (Key == std::string("pad_") + ActionKeys[I]) V.Pad[I] = Num;
            }
        }
    }
    if (!SawFrameRate && LegacyFps120) V.FrameRate = 120;
    if (const std::string FrameRate = Utils::GetEnv("SPLATPORT_FRAME_RATE"); !FrameRate.empty())
        V.FrameRate = std::atoi(FrameRate.c_str());
    if (const std::string FpsOverlay = Utils::GetEnv("SPLATPORT_FPS_OVERLAY"); !FpsOverlay.empty())
        V.FpsOverlay = FpsOverlay[0] != '0';
    if (const std::string SimpleOverlay = Utils::GetEnv("SPLATPORT_SIMPLE_OVERLAY"); !SimpleOverlay.empty())
        V.SimpleOverlay = SimpleOverlay[0] != '0';
    if (const std::string Gyro = Utils::GetEnv("SPLATPORT_GYRO"); !Gyro.empty()) V.Gyro = Gyro[0] != '0';
    if (const std::string AutoPitchEnv = Utils::GetEnv({"SPLATPORT_DISABLE_AUTO_PITCH", "RBREW_DISABLE_AUTO_PITCH"});
        !AutoPitchEnv.empty()) {
        const std::string Lower = Utils::ToLower(AutoPitchEnv);
        V.DisableAutoPitch = (Lower == "1" || Lower == "true" || Lower == "on" || Lower == "yes");
    }
}

} // namespace SplatPortEngine::Runtime::Settings::Detail
