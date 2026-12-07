#include "Core/Settings.hpp"
#include "Core/BenchmarkInput.hpp"
#include "Core/Paths.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <sstream>

namespace SplatPortEngine::Runtime::Settings {

namespace Detail {

extern const char* const ActionKeys[ActionCount];
extern const char* const ResolutionNames[static_cast<int>(Resolution::Count)];
std::mutex& Lock();
Values& StoredValues();
int& StoredActiveResolution();
void WriteIni(const Values& V);
void ApplyIniFile(Values& V, int& BindingsVersion, bool& SawFrameRate);

} // namespace Detail

Values::Values() {
    DefaultBindings(Keys, Pad);
}

void DefaultBindings(std::array<int, ActionCount>& Keys, std::array<int, ActionCount>& Pad) {
    Keys.fill(Unbound);
    Pad.fill(Unbound);

    Keys[static_cast<int>(Action::A)] = 40;
    Keys[static_cast<int>(Action::B)] = 44;
    Keys[static_cast<int>(Action::X)] = 20;
    Keys[static_cast<int>(Action::Y)] = 8;
    Keys[static_cast<int>(Action::R)] = 21;
    Keys[static_cast<int>(Action::Plus)] = 9;
    Keys[static_cast<int>(Action::Minus)] = 10;
    Keys[static_cast<int>(Action::Home)] = 11;
    Keys[static_cast<int>(Action::Zr)] = MouseBase + 1;
    Keys[static_cast<int>(Action::Zl)] = MouseBase + 3;
    Keys[static_cast<int>(Action::MoveUp)] = 26;
    Keys[static_cast<int>(Action::MoveDown)] = 22;
    Keys[static_cast<int>(Action::MoveLeft)] = 4;
    Keys[static_cast<int>(Action::MoveRight)] = 7;
    Keys[static_cast<int>(Action::StickR)] = MouseBase + 2;
    Keys[static_cast<int>(Action::StickL)] = 6;
    Keys[static_cast<int>(Action::L)] = 29;
    Keys[static_cast<int>(Action::Up)] = 30;
    Keys[static_cast<int>(Action::Down)] = 31;
    Keys[static_cast<int>(Action::Left)] = 32;
    Keys[static_cast<int>(Action::Right)] = 33;

    Pad[static_cast<int>(Action::B)] = 0;
    Pad[static_cast<int>(Action::A)] = 1;
    Pad[static_cast<int>(Action::Y)] = 2;
    Pad[static_cast<int>(Action::X)] = 3;
    Pad[static_cast<int>(Action::Minus)] = 4;
    Pad[static_cast<int>(Action::Home)] = 5;
    Pad[static_cast<int>(Action::Plus)] = 6;
    Pad[static_cast<int>(Action::StickL)] = 7;
    Pad[static_cast<int>(Action::StickR)] = 8;
    Pad[static_cast<int>(Action::L)] = 9;
    Pad[static_cast<int>(Action::R)] = 10;
    Pad[static_cast<int>(Action::Up)] = 11;
    Pad[static_cast<int>(Action::Down)] = 12;
    Pad[static_cast<int>(Action::Left)] = 13;
    Pad[static_cast<int>(Action::Right)] = 14;
    Pad[static_cast<int>(Action::Zl)] = PadTriggerLeft;
    Pad[static_cast<int>(Action::Zr)] = PadTriggerRight;
}

void Normalize(Values& V) {
    V.ResolutionIndex = std::clamp(V.ResolutionIndex, 0, static_cast<int>(Resolution::Count) - 1);
    V.AnisotropicFiltering = Renderer::Ui::SanitizeAnisotropy(V.AnisotropicFiltering);
    V.AaMode = std::clamp(V.AaMode, 0, static_cast<int>(Renderer::Ui::AntiAliasingMode::Count) - 1);
    V.AntiAliasing = (V.AaMode != static_cast<int>(Renderer::Ui::AntiAliasingMode::Off));
    V.Upscaler = std::clamp(V.Upscaler, 0, static_cast<int>(Renderer::Ui::UpscalerMode::Count) - 1);
    V.UpscalerSharpness = std::clamp(V.UpscalerSharpness, 0, 100);
    V.GyroSensitivity = std::clamp(V.GyroSensitivity, 25, 300);
    V.MouseSensitivity = std::clamp(V.MouseSensitivity, 25, 400);
    V.Volume = std::clamp(V.Volume, 0, 100);
    V.CameraFov = std::clamp(V.CameraFov, 40, 90);
    V.CameraDistance = std::clamp(V.CameraDistance, 50, 250);
    V.CameraHeight = std::clamp(V.CameraHeight, -20, 60);
    if (V.FrameRate != 30 && V.FrameRate != 120 && V.FrameRate != 180) V.FrameRate = 60;
    for (int I = 0; I < ActionCount; ++I) {
        const int Key = V.Keys[I];
        const int Btn = V.Pad[I];
        if (Key < Unbound || (Key >= 512 && Key < MouseBase) || Key > MouseBase + 5) V.Keys[I] = Unbound;
        if (Btn < Unbound || Btn == PadTouchpad || (Btn > 20 && Btn != PadTriggerLeft && Btn != PadTriggerRight) ||
            I >= FirstMoveAction) {
            V.Pad[I] = Unbound;
        }
    }
}

static void PublishValues(const Values& V) {
    GFps120.store(V.FrameRate >= 120, std::memory_order_relaxed);
    GFps180.store(V.FrameRate == 180, std::memory_order_relaxed);
    GFps30.store(V.FrameRate == 30, std::memory_order_relaxed);
    GGsync.store(V.Gsync, std::memory_order_relaxed);
    GRumble.store(V.Rumble, std::memory_order_relaxed);
    GGyro.store(V.Gyro, std::memory_order_relaxed);
    GGyroInvertPitch.store(V.GyroInvertPitch, std::memory_order_relaxed);
    GGyroScale.store(V.GyroSensitivity / 100.0f, std::memory_order_relaxed);
    GMouseScale.store(V.MouseSensitivity / 100.0f, std::memory_order_relaxed);
    GMouseDirect.store(V.MouseDirect, std::memory_order_relaxed);
    GDisableAutoPitch.store(V.DisableAutoPitch, std::memory_order_relaxed);
    GVolume.store(V.Volume / 100.0f, std::memory_order_relaxed);
    GConfirmQuit.store(V.ConfirmQuit, std::memory_order_relaxed);
    GCameraFov.store(V.CameraFov, std::memory_order_relaxed);
    GCameraDistance.store(V.CameraDistance, std::memory_order_relaxed);
    GCameraHeight.store(V.CameraHeight, std::memory_order_relaxed);
    for (int I = 0; I < ActionCount; ++I) {
        GKeys[I].store(V.Keys[I], std::memory_order_relaxed);
        GPad[I].store(V.Pad[I], std::memory_order_relaxed);
    }
    auto& Disp = Renderer::Ui::GetDisplayConfig();
    Disp.Fullscreen.store(V.Fullscreen, std::memory_order_relaxed);
    Disp.Borderless.store(V.Borderless, std::memory_order_relaxed);
    Disp.Gsync.store(V.Gsync, std::memory_order_relaxed);
    Disp.Fps120.store(V.FrameRate >= 120, std::memory_order_relaxed);
    Disp.Fps180.store(V.FrameRate == 180, std::memory_order_relaxed);
    Disp.AnisotropicFiltering.store(V.AnisotropicFiltering, std::memory_order_relaxed);
    Disp.AaMode.store(V.AaMode, std::memory_order_relaxed);
    Disp.Upscaler.store(V.Upscaler, std::memory_order_relaxed);
    Disp.UpscalerSharpness.store(V.UpscalerSharpness, std::memory_order_relaxed);
    Disp.ShowPerfOverlay.store(V.FpsOverlay, std::memory_order_relaxed);
    Disp.ShowSimpleOverlay.store(V.SimpleOverlay, std::memory_order_relaxed);
    if (!Disp.HasExplicitTargetSize.load(std::memory_order_relaxed)) {
        uint32_t W = 1280u, H = 720u;
        switch (static_cast<Resolution>(V.ResolutionIndex)) {
        case Resolution::P1080:
            W = 1920u;
            H = 1080u;
            break;
        case Resolution::P1440:
            W = 2560u;
            H = 1440u;
            break;
        case Resolution::P4K:
            W = 3840u;
            H = 2160u;
            break;
        case Resolution::P8K:
            W = 7680u;
            H = 4320u;
            break;
        case Resolution::Native:
            W = 0u;
            H = 0u;
            break;
        case Resolution::P720:
        default:
            W = 1280u;
            H = 720u;
            break;
        }
        Disp.TargetWidth.store(W, std::memory_order_relaxed);
        Disp.TargetHeight.store(H, std::memory_order_relaxed);
    }
}

void Load() {
    std::lock_guard Guard(Detail::Lock());
    Values V;
    bool SawFrameRate = false;
    int BindingsVer = 1;
    Detail::ApplyIniFile(V, BindingsVer, SawFrameRate);
    if (BindingsVer < 2) {
        std::array<int, ActionCount> DefK{}, DefP{};
        DefaultBindings(DefK, DefP);
        for (int Act : {static_cast<int>(Action::StickR), static_cast<int>(Action::StickL), static_cast<int>(Action::L),
                        static_cast<int>(Action::Up), static_cast<int>(Action::Down), static_cast<int>(Action::Left),
                        static_cast<int>(Action::Right)}) {
            if (V.Keys[Act] != Unbound) continue;
            bool Used = false;
            for (int Other = 0; Other < ActionCount; ++Other) Used |= (V.Keys[Other] == DefK[Act]);
            if (!Used) V.Keys[Act] = DefK[Act];
        }
    }
    Normalize(V);
    Detail::StoredActiveResolution() = V.ResolutionIndex;
    Detail::StoredValues() = V;
    Renderer::Ui::LoadDisplayConfig(ResolveSettingsPath().string());
    PublishValues(V);
}

Values Get() {
    std::lock_guard Guard(Detail::Lock());
    return Detail::StoredValues();
}

void Set(const Values& NewValues) {
    Values V = NewValues;
    Normalize(V);
    std::lock_guard Guard(Detail::Lock());
    Detail::StoredValues() = V;
    PublishValues(V);
    Detail::WriteIni(V);
}

int ActiveResolution() {
    std::lock_guard Guard(Detail::Lock());
    return Detail::StoredActiveResolution();
}

} // namespace SplatPortEngine::Runtime::Settings

namespace SplatPortEngine::Runtime::Benchmark {

bool QueryScriptedInput(ScriptInput& Out) {
    const std::string Path = Utils::GetEnv("SPLATPORT_INPUT_SCRIPT");
    if (Path.empty()) return false;
    (void)Out;
    return false;
}

} // namespace SplatPortEngine::Runtime::Benchmark
