#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace SplatPortEngine::Renderer::Ui {

// Cross-thread display and framerate preferences persisted in settings.ini.
struct DisplayConfig {
    std::atomic<bool> Fullscreen{false};
    std::atomic<bool> Borderless{false};
    std::atomic<bool> Gsync{true};
    std::atomic<bool> Fps120{false};
    std::atomic<bool> Fps180{false};
    std::atomic<bool> ForceNativeAspect{false};
    std::atomic<int> MaxAnisotropy{16};
    std::atomic<uint32_t> TargetWidth{1280u};
    std::atomic<uint32_t> TargetHeight{720u};
    std::atomic<float> ImGuiScale{1.0f};
    std::atomic<bool> ShowSimpleOverlay{false};
    std::atomic<bool> ShowPerfOverlay{false};
};

DisplayConfig& GetDisplayConfig();
void LoadDisplayConfig(const std::string& Path);
void SaveDisplayConfig(const std::string& Path);

} // namespace SplatPortEngine::Renderer::Ui
