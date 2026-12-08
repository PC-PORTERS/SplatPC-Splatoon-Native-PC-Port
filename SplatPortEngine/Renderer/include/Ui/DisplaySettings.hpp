#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

namespace SplatPortEngine::Renderer::Ui {

enum class AntiAliasingMode : int { Off = 0, Fxaa = 1, Smaa = 2, Count = 3 };
enum class UpscalerMode : int { Off = 0, Fsr = 1, Anime4K = 2, Count = 3 };

inline int SanitizeAnisotropy(int Value) {
    if (Value <= 1) return 0;
    if (Value <= 2) return 2;
    if (Value <= 4) return 4;
    if (Value <= 8) return 8;
    return 16;
}

inline int ParseAaMode(std::string_view Value) {
    if (Value == "0" || Value == "off" || Value == "Off") return static_cast<int>(AntiAliasingMode::Off);
    if (Value == "1" || Value == "fxaa" || Value == "FXAA") return static_cast<int>(AntiAliasingMode::Fxaa);
    if (Value == "2" || Value == "smaa" || Value == "SMAA") return static_cast<int>(AntiAliasingMode::Smaa);
    return -1;
}

inline int ParseUpscalerMode(std::string_view Value) {
    if (Value == "0" || Value == "off" || Value == "Off") return static_cast<int>(UpscalerMode::Off);
    if (Value == "1" || Value == "fsr" || Value == "FSR" || Value == "fsr1") return static_cast<int>(UpscalerMode::Fsr);
    if (Value == "2" || Value == "anime4k" || Value == "Anime4K") return static_cast<int>(UpscalerMode::Anime4K);
    return -1;
}

// Cross-thread display and framerate preferences persisted in settings.ini.
struct DisplayConfig {
    std::atomic<bool> Fullscreen{false};
    std::atomic<bool> Borderless{false};
    std::atomic<bool> Gsync{true};
    std::atomic<bool> Fps120{false};
    std::atomic<bool> Fps180{false};
    std::atomic<bool> ForceNativeAspect{false};
    std::atomic<int> MaxAnisotropy{16};
    std::atomic<int> AnisotropicFiltering{0};
    std::atomic<int> AaMode{static_cast<int>(AntiAliasingMode::Fxaa)};
    std::atomic<int> Upscaler{static_cast<int>(UpscalerMode::Off)};
    std::atomic<int> UpscalerSharpness{70};
    std::atomic<uint32_t> TargetWidth{1280u};
    std::atomic<uint32_t> TargetHeight{720u};
    std::atomic<bool> HasExplicitTargetSize{false};
    std::atomic<bool> ShowSimpleOverlay{false};
    std::atomic<bool> ShowPerfOverlay{false};
};

DisplayConfig& GetDisplayConfig();
void LoadDisplayConfig(const std::string& Path);
void SaveDisplayConfig(const std::string& Path);

} // namespace SplatPortEngine::Renderer::Ui
