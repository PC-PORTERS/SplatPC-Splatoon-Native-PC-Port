#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace SplatPortEngine::Runtime::Settings {

enum class Resolution : int { P720 = 0, P1080 = 1, P1440 = 2, P4K = 3, P8K = 4, Native = 5, Count = 6 };

enum class Action : int {
    A = 0,
    B,
    X,
    Y,
    L,
    R,
    Zl,
    Zr,
    Plus,
    Minus,
    Home,
    Up,
    Down,
    Left,
    Right,
    StickL,
    StickR,
    MoveUp,
    MoveDown,
    MoveLeft,
    MoveRight,
    Count
};

inline constexpr int ActionCount = static_cast<int>(Action::Count);
inline constexpr int FirstMoveAction = static_cast<int>(Action::MoveUp);
inline constexpr int Unbound = -1;
inline constexpr int MouseBase = 1000;
inline constexpr int PadTriggerLeft = 100;
inline constexpr int PadTriggerRight = 101;
inline constexpr int PadTouchpad = 20;

struct Values {
    int ResolutionIndex{0};
    int FrameRate{60};
    bool Gsync{false};
    bool Fullscreen{false};
    bool Borderless{false};
    bool Rumble{false};
    bool FpsOverlay{false};
    bool SimpleOverlay{false};
    bool ConfirmQuit{true};
    int AnisotropicFiltering{0};
    bool AntiAliasing{true};
    int AaMode{1};   // AntiAliasingMode::Fxaa
    int Upscaler{0}; // UpscalerMode::Off
    int UpscalerSharpness{70};
    bool Gyro{true};
    int GyroSensitivity{100};
    bool GyroInvertPitch{false};
    int MouseSensitivity{100};
    bool MouseDirect{true};
    bool DisableAutoPitch{false};
    int Volume{100};
    int CameraFov{55};
    int CameraDistance{100};
    int CameraHeight{0};
    std::array<int, ActionCount> Keys{};
    std::array<int, ActionCount> Pad{};

    Values();
};

void DefaultBindings(std::array<int, ActionCount>& Keys, std::array<int, ActionCount>& Pad);
void Load();
Values Get();
void Set(const Values& NewValues);
void Normalize(Values& Target);
int ActiveResolution();

inline std::atomic<bool> GFps120{false};
inline std::atomic<bool> GFps180{false};
inline std::atomic<bool> GFps30{false};
inline std::atomic<bool> GGsync{false};
inline std::atomic<bool> GRumble{false};
inline std::atomic<bool> GGyro{true};
inline std::atomic<bool> GGyroInvertPitch{false};
inline std::atomic<float> GGyroScale{1.0f};
inline std::atomic<float> GMouseScale{1.0f};
inline std::atomic<bool> GMouseDirect{true};
inline std::atomic<bool> GDisableAutoPitch{false};
inline std::atomic<float> GVolume{1.0f};
inline std::atomic<bool> GConfirmQuit{true};
inline std::atomic<int> GCameraFov{55};
inline std::atomic<int> GCameraDistance{100};
inline std::atomic<int> GCameraHeight{0};
inline std::array<std::atomic<int>, ActionCount> GKeys{};
inline std::array<std::atomic<int>, ActionCount> GPad{};

} // namespace SplatPortEngine::Runtime::Settings
