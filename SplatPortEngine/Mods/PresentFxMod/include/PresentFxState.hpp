#pragma once

#include "SplatModApi.hpp"

#include <atomic>
#include <string>

namespace SplatPortEngine::Mods::PresentFx {

enum class AntiAliasingMode : int { Off = 0, Fxaa = 1, Smaa = 2, Count = 3 };
enum class UpscalerMode : int { Off = 0, Fsr = 1, Anime4K = 2, Count = 3 };

struct ModState {
    const SplatModHost* Host{nullptr};
    SplatModHookHandle MenuHandle{0};
    SplatModHookHandle RenderHandle{0};
    std::atomic<int> AaMode{static_cast<int>(AntiAliasingMode::Fxaa)};
    std::atomic<int> Upscaler{static_cast<int>(UpscalerMode::Off)};
    std::atomic<int> Sharpness{70};
    std::atomic<bool> SaveFailed{false};
};

ModState& GetModState();
void LoadConfig();
bool SaveConfig();
int ParseAaMode(const std::string& Value);
int ParseUpscalerMode(const std::string& Value);

} // namespace SplatPortEngine::Mods::PresentFx
