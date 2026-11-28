#include "Core/Settings.hpp"
#include "Core/Paths.hpp"

#include <cstdlib>
#include <cstring>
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
                                            "plaza_60fps",
                                            "frame_rate",
                                            "fps120",
                                            "gsync",
                                            "fullscreen",
                                            "borderless",
                                            "rumble",
                                            "fps_overlay",
                                            "confirm_quit",
                                            "simple_overlay",
                                            "gyro",
                                            "gyro_sensitivity",
                                            "gyro_invert_pitch",
                                            "mouse_sensitivity",
                                            "mouse_direct",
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
        << "plaza_60fps=" << V.Plaza60Fps << "\n"
        << "frame_rate=" << V.FrameRate << "\n"
        << "gsync=" << V.Gsync << "\n"
        << "fullscreen=" << V.Fullscreen << "\n"
        << "borderless=" << V.Borderless << "\n"
        << "rumble=" << V.Rumble << "\n"
        << "fps_overlay=" << V.FpsOverlay << "\n"
        << "simple_overlay=" << V.SimpleOverlay << "\n"
        << "confirm_quit=" << V.ConfirmQuit << "\n"
        << "gyro=" << V.Gyro << "\n"
        << "gyro_sensitivity=" << V.GyroSensitivity << "\n"
        << "gyro_invert_pitch=" << V.GyroInvertPitch << "\n"
        << "mouse_sensitivity=" << V.MouseSensitivity << "\n"
        << "mouse_direct=" << V.MouseDirect << "\n"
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

static bool EnvPresent(const char* Name) {
    const char* V = std::getenv(Name);
    return V && *V;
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
        } else if (Key == "plaza_60fps")
            V.Plaza60Fps = Num != 0;
        else if (Key == "fps120")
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
        else if (Key == "confirm_quit")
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
    if (EnvPresent("RBREW_PLAZA_60FPS")) V.Plaza60Fps = std::getenv("RBREW_PLAZA_60FPS")[0] != '0';
    if (EnvPresent("RBREW_FRAME_RATE")) V.FrameRate = std::atoi(std::getenv("RBREW_FRAME_RATE"));
    if (EnvPresent("RBREW_FPS_OVERLAY")) V.FpsOverlay = std::getenv("RBREW_FPS_OVERLAY")[0] != '0';
    if (EnvPresent("RBREW_SIMPLE_OVERLAY")) V.SimpleOverlay = std::getenv("RBREW_SIMPLE_OVERLAY")[0] != '0';
    if (EnvPresent("RBREW_GYRO")) V.Gyro = std::getenv("RBREW_GYRO")[0] != '0';
}

} // namespace SplatPortEngine::Runtime::Settings::Detail
